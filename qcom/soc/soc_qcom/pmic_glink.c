// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2019-2020, The Linux Foundation. All rights reserved.
 * Copyright (c) 2022, Linaro Ltd
 *
 * kalama (SM8550) 6.18 port:
 *  - one instance per "qcom,pmic-glink" node, keyed by its
 *    qcom,pmic-glink-channel (PMIC_RTR_ADSP_APPS for the charger router,
 *    PMIC_LOGS_ADSP_APPS for the ADSP charger logs);
 *  - the UCSI/altmode services of the router instance are auxiliary devices
 *    (upstream model), every other child node becomes a platform device once
 *    the channel is up (downstream model), for the Motorola charger stack;
 *  - the downstream pmic_glink_register_client()/pmic_glink_write() API is
 *    provided on top of the upstream client API, with callbacks delivered
 *    in process context like the msm-5.15 driver did.
 */
#include <linux/auxiliary_bus.h>
#include <linux/cleanup.h>
#include <linux/delay.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/rpmsg.h>
#include <linux/slab.h>
#include <linux/soc/qcom/pdr.h>
#include <linux/soc/qcom/pmic_glink.h>
#include <linux/spinlock.h>
#include <linux/workqueue.h>

#define PMIC_GLINK_SEND_TIMEOUT (5 * HZ)
#define PMIC_GLINK_ROUTER_CHANNEL "PMIC_RTR_ADSP_APPS"

enum {
	PMIC_GLINK_CLIENT_BATT = 0,
	PMIC_GLINK_CLIENT_ALTMODE,
	PMIC_GLINK_CLIENT_UCSI,
};

struct pmic_glink {
	struct device *dev;
	struct pdr_handle *pdr;
	const char *channel;
	struct list_head node;

	struct rpmsg_endpoint *ept;

	unsigned long client_mask;

	struct auxiliary_device altmode_aux;
	struct auxiliary_device ps_aux;
	struct auxiliary_device ucsi_aux;

	/* serializing client_state and pdr_state updates */
	struct mutex state_lock;
	unsigned int client_state;
	unsigned int pdr_state;

	/* serializing clients list updates */
	spinlock_t client_lock;
	struct list_head clients;

	/* downstream-style child platform devices, created once channel is up */
	struct work_struct populate_work;
	bool populated;
	struct workqueue_struct *wq;
};

/* All probed instances; the router instance is the default for lookups. */
static LIST_HEAD(pmic_glink_list);
static DEFINE_MUTEX(__pmic_glink_lock);

struct pmic_glink_legacy_evt {
	struct list_head node;
	bool is_state;
	enum pmic_glink_state state;
	size_t len;
	u8 data[];
};

struct pmic_glink_client {
	struct list_head node;

	struct pmic_glink *pg;
	unsigned int id;

	void (*cb)(const void *data, size_t len, void *priv);
	void (*pdr_notify)(void *priv, int state);
	void *priv;

	/* downstream API clients only */
	bool legacy;
	const char *name;
	int (*msg_cb)(void *priv, void *data, size_t len);
	void (*state_cb)(void *priv, enum pmic_glink_state state);
	void *legacy_priv;
	spinlock_t evt_lock;
	struct list_head evts;
	struct work_struct evt_work;
};

void pmic_glink_client_unregister(struct pmic_glink_client *client)
{
	struct pmic_glink *pg = client->pg;
	unsigned long flags;

	spin_lock_irqsave(&pg->client_lock, flags);
	list_del_init(&client->node);
	spin_unlock_irqrestore(&pg->client_lock, flags);
}
EXPORT_SYMBOL_GPL(pmic_glink_client_unregister);

static void _devm_pmic_glink_release_client(struct device *dev, void *res)
{
	pmic_glink_client_unregister(res);
}

struct pmic_glink_client *devm_pmic_glink_client_alloc(struct device *dev,
						       unsigned int id,
						       void (*cb)(const void *, size_t, void *),
						       void (*pdr)(void *, int),
						       void *priv)
{
	struct pmic_glink_client *client;
	struct pmic_glink *pg = dev_get_drvdata(dev->parent);

	client = devres_alloc(_devm_pmic_glink_release_client, sizeof(*client), GFP_KERNEL);
	if (!client)
		return ERR_PTR(-ENOMEM);

	client->pg = pg;
	client->id = id;
	client->cb = cb;
	client->pdr_notify = pdr;
	client->priv = priv;
	INIT_LIST_HEAD(&client->node);

	devres_add(dev, client);

	return client;
}
EXPORT_SYMBOL_GPL(devm_pmic_glink_client_alloc);

void pmic_glink_client_register(struct pmic_glink_client *client)
{
	struct pmic_glink *pg = client->pg;
	unsigned long flags;

	guard(mutex)(&pg->state_lock);
	spin_lock_irqsave(&pg->client_lock, flags);

	list_add(&client->node, &pg->clients);
	client->pdr_notify(client->priv, pg->client_state);

	spin_unlock_irqrestore(&pg->client_lock, flags);
}
EXPORT_SYMBOL_GPL(pmic_glink_client_register);

int pmic_glink_send(struct pmic_glink_client *client, void *data, size_t len)
{
	struct pmic_glink *pg = client->pg;
	bool timeout_reached = false;
	unsigned long start;
	int ret;

	guard(mutex)(&pg->state_lock);
	if (!pg->ept) {
		return -ECONNRESET;
	}

	start = jiffies;
	for (;;) {
		ret = rpmsg_send(pg->ept, data, len);
		if (ret != -EAGAIN)
			break;

		if (timeout_reached) {
			ret = -ETIMEDOUT;
			break;
		}

		usleep_range(1000, 5000);
		timeout_reached = time_after(jiffies, start + PMIC_GLINK_SEND_TIMEOUT);
	}

	return ret;
}
EXPORT_SYMBOL_GPL(pmic_glink_send);

/* ---- downstream (msm-5.15) client API ---------------------------------- */

static void pmic_glink_legacy_queue(struct pmic_glink_client *client,
				    struct pmic_glink_legacy_evt *evt)
{
	unsigned long flags;

	spin_lock_irqsave(&client->evt_lock, flags);
	list_add_tail(&evt->node, &client->evts);
	spin_unlock_irqrestore(&client->evt_lock, flags);

	queue_work(client->pg->wq, &client->evt_work);
}

static void pmic_glink_legacy_rx(const void *data, size_t len, void *priv)
{
	struct pmic_glink_client *client = priv;
	struct pmic_glink_legacy_evt *evt;

	evt = kmalloc(struct_size(evt, data, len), GFP_ATOMIC);
	if (!evt)
		return;

	evt->is_state = false;
	evt->len = len;
	memcpy(evt->data, data, len);
	pmic_glink_legacy_queue(client, evt);
}

static void pmic_glink_legacy_pdr(void *priv, int state)
{
	struct pmic_glink_client *client = priv;
	struct pmic_glink_legacy_evt *evt;

	if (!client->state_cb)
		return;

	evt = kzalloc(sizeof(*evt), GFP_ATOMIC);
	if (!evt)
		return;

	evt->is_state = true;
	evt->state = state == SERVREG_SERVICE_STATE_UP ? PMIC_GLINK_STATE_UP :
							 PMIC_GLINK_STATE_DOWN;
	pmic_glink_legacy_queue(client, evt);
}

static void pmic_glink_legacy_work(struct work_struct *work)
{
	struct pmic_glink_client *client = container_of(work,
					struct pmic_glink_client, evt_work);
	struct pmic_glink_legacy_evt *evt;
	unsigned long flags;

	for (;;) {
		spin_lock_irqsave(&client->evt_lock, flags);
		evt = list_first_entry_or_null(&client->evts,
					       struct pmic_glink_legacy_evt, node);
		if (evt)
			list_del(&evt->node);
		spin_unlock_irqrestore(&client->evt_lock, flags);

		if (!evt)
			break;

		if (evt->is_state)
			client->state_cb(client->legacy_priv, evt->state);
		else
			client->msg_cb(client->legacy_priv, evt->data, evt->len);
		kfree(evt);
	}
}

static bool pmic_glink_is_instance_dev(struct device *dev);

static struct pmic_glink *pmic_glink_lookup(struct device *dev)
{
	struct pmic_glink *pg;

	lockdep_assert_held(&__pmic_glink_lock);

	/* Children of a pmic_glink node talk over that node's channel. */
	if (dev && dev->parent && pmic_glink_is_instance_dev(dev->parent)) {
		list_for_each_entry(pg, &pmic_glink_list, node)
			if (pg->dev == dev->parent)
				return pg;
	}

	list_for_each_entry(pg, &pmic_glink_list, node)
		if (!strcmp(pg->channel, PMIC_GLINK_ROUTER_CHANNEL))
			return pg;

	return NULL;
}

struct pmic_glink_client *pmic_glink_register_client(struct device *dev,
			const struct pmic_glink_client_data *client_data)
{
	struct pmic_glink_client *client;
	struct pmic_glink *pg;
	unsigned long flags;

	if (!dev || !client_data || !client_data->msg_cb)
		return ERR_PTR(-EINVAL);

	guard(mutex)(&__pmic_glink_lock);
	pg = pmic_glink_lookup(dev);
	if (!pg)
		return ERR_PTR(-EPROBE_DEFER);

	client = kzalloc(sizeof(*client), GFP_KERNEL);
	if (!client)
		return ERR_PTR(-ENOMEM);

	client->pg = pg;
	client->id = client_data->id;
	client->cb = pmic_glink_legacy_rx;
	client->pdr_notify = pmic_glink_legacy_pdr;
	client->priv = client;
	client->legacy = true;
	client->name = kstrdup_const(client_data->name ?: dev_name(dev), GFP_KERNEL);
	client->msg_cb = client_data->msg_cb;
	client->state_cb = client_data->state_cb;
	client->legacy_priv = client_data->priv;
	spin_lock_init(&client->evt_lock);
	INIT_LIST_HEAD(&client->evts);
	INIT_WORK(&client->evt_work, pmic_glink_legacy_work);
	INIT_LIST_HEAD(&client->node);

	/*
	 * Unlike pmic_glink_client_register(), the downstream API reports only
	 * state transitions after registration, not the current state.
	 */
	guard(mutex)(&pg->state_lock);
	spin_lock_irqsave(&pg->client_lock, flags);
	list_add_tail(&client->node, &pg->clients);
	spin_unlock_irqrestore(&pg->client_lock, flags);

	dev_dbg(pg->dev, "%s registered for owner %u on %s\n", client->name,
		client->id, pg->channel);

	return client;
}
EXPORT_SYMBOL_GPL(pmic_glink_register_client);

int pmic_glink_unregister_client(struct pmic_glink_client *client)
{
	struct pmic_glink_legacy_evt *evt, *tmp;

	if (IS_ERR_OR_NULL(client) || !client->legacy)
		return -EINVAL;

	pmic_glink_client_unregister(client);
	cancel_work_sync(&client->evt_work);

	list_for_each_entry_safe(evt, tmp, &client->evts, node) {
		list_del(&evt->node);
		kfree(evt);
	}

	kfree_const(client->name);
	kfree(client);

	return 0;
}
EXPORT_SYMBOL_GPL(pmic_glink_unregister_client);

int pmic_glink_write(struct pmic_glink_client *client, void *data, size_t len)
{
	if (IS_ERR_OR_NULL(client) || !data || !len)
		return -EINVAL;

	return pmic_glink_send(client, data, len);
}
EXPORT_SYMBOL_GPL(pmic_glink_write);

/* ---- transport ---------------------------------------------------------- */

static int pmic_glink_rpmsg_callback(struct rpmsg_device *rpdev, void *data,
				     int len, void *priv, u32 addr)
{
	struct pmic_glink_client *client;
	struct pmic_glink_hdr *hdr;
	struct pmic_glink *pg = dev_get_drvdata(&rpdev->dev);
	unsigned long flags;

	if (len < sizeof(*hdr)) {
		dev_warn(pg->dev, "ignoring truncated message\n");
		return 0;
	}

	hdr = data;

	spin_lock_irqsave(&pg->client_lock, flags);
	list_for_each_entry(client, &pg->clients, node) {
		if (client->id == le32_to_cpu(hdr->owner))
			client->cb(data, len, client->priv);
	}
	spin_unlock_irqrestore(&pg->client_lock, flags);

	return 0;
}

static void pmic_glink_aux_release(struct device *dev)
{
	of_node_put(dev->of_node);
}

static int pmic_glink_add_aux_device(struct pmic_glink *pg,
				     struct auxiliary_device *aux,
				     const char *name, const char *child_compat)
{
	struct device *parent = pg->dev;
	struct device_node *np;
	int ret;

	aux->name = name;
	aux->dev.parent = parent;
	aux->dev.release = pmic_glink_aux_release;
	/* Older board descriptions keep each service's properties in a child. */
	np = of_get_compatible_child(parent->of_node, child_compat);
	if (np) {
		device_set_node(&aux->dev, of_fwnode_handle(np));
		aux->dev.of_node_reused = true;
	} else {
		device_set_of_node_from_dev(&aux->dev, parent);
	}
	ret = auxiliary_device_init(aux);
	if (ret) {
		of_node_put(aux->dev.of_node);
		return ret;
	}

	ret = auxiliary_device_add(aux);
	if (ret)
		auxiliary_device_uninit(aux);

	return ret;
}

static void pmic_glink_del_aux_device(struct pmic_glink *pg,
				      struct auxiliary_device *aux)
{
	auxiliary_device_delete(aux);
	auxiliary_device_uninit(aux);
}

/* Child services bound through the auxiliary bus, not as platform devices. */
static const char * const pmic_glink_aux_compats[] = {
	"qcom,ucsi-glink",
	"qcom,altmode-glink",
};

static void pmic_glink_populate_work(struct work_struct *work)
{
	struct pmic_glink *pg = container_of(work, struct pmic_glink, populate_work);
	struct device_node *child;
	int i;

	for_each_available_child_of_node(pg->dev->of_node, child) {
		bool aux = false;

		if (!of_property_present(child, "compatible"))
			continue;

		for (i = 0; i < ARRAY_SIZE(pmic_glink_aux_compats); i++)
			if (of_device_is_compatible(child, pmic_glink_aux_compats[i]))
				aux = true;
		if (aux && pg->client_mask)
			continue;

		if (!of_platform_device_create(child, NULL, pg->dev))
			dev_warn(pg->dev, "failed to create device for %pOF\n", child);
	}
}

static void pmic_glink_state_notify_clients(struct pmic_glink *pg)
{
	struct pmic_glink_client *client;
	unsigned int new_state = pg->client_state;
	unsigned long flags;

	if (pg->client_state != SERVREG_SERVICE_STATE_UP) {
		if (pg->pdr_state == SERVREG_SERVICE_STATE_UP && pg->ept)
			new_state = SERVREG_SERVICE_STATE_UP;
	} else {
		if (pg->pdr_state == SERVREG_SERVICE_STATE_DOWN || !pg->ept)
			new_state = SERVREG_SERVICE_STATE_DOWN;
	}

	if (new_state != pg->client_state) {
		spin_lock_irqsave(&pg->client_lock, flags);
		list_for_each_entry(client, &pg->clients, node)
			client->pdr_notify(client->priv, new_state);
		spin_unlock_irqrestore(&pg->client_lock, flags);
		pg->client_state = new_state;

		/* msm-5.15 created the child devices once the channel was up */
		if (new_state == SERVREG_SERVICE_STATE_UP && !pg->populated) {
			pg->populated = true;
			queue_work(pg->wq, &pg->populate_work);
		}
	}
}

static void pmic_glink_pdr_callback(int state, char *svc_path, void *priv)
{
	struct pmic_glink *pg = priv;

	guard(mutex)(&pg->state_lock);
	pg->pdr_state = state;

	pmic_glink_state_notify_clients(pg);
}

static int pmic_glink_rpmsg_probe(struct rpmsg_device *rpdev)
{
	struct pmic_glink *pg, *found = NULL;

	guard(mutex)(&__pmic_glink_lock);
	list_for_each_entry(pg, &pmic_glink_list, node)
		if (!strcmp(pg->channel, rpdev->id.name))
			found = pg;
	if (!found)
		return dev_err_probe(&rpdev->dev, -EPROBE_DEFER,
				     "no pmic_glink device for %s\n", rpdev->id.name);
	pg = found;

	dev_set_drvdata(&rpdev->dev, pg);

	guard(mutex)(&pg->state_lock);
	pg->ept = rpdev->ept;
	pmic_glink_state_notify_clients(pg);

	return 0;
}

static void pmic_glink_rpmsg_remove(struct rpmsg_device *rpdev)
{
	struct pmic_glink *pg = dev_get_drvdata(&rpdev->dev);

	if (!pg)
		return;

	guard(mutex)(&pg->state_lock);
	pg->ept = NULL;
	pmic_glink_state_notify_clients(pg);
}

static const struct rpmsg_device_id pmic_glink_rpmsg_id_match[] = {
	{ PMIC_GLINK_ROUTER_CHANNEL },
	{ "PMIC_LOGS_ADSP_APPS" },
	{}
};

static struct rpmsg_driver pmic_glink_rpmsg_driver = {
	.probe = pmic_glink_rpmsg_probe,
	.remove = pmic_glink_rpmsg_remove,
	.callback = pmic_glink_rpmsg_callback,
	.id_table = pmic_glink_rpmsg_id_match,
	.drv  = {
		.name  = "qcom_pmic_glink_rpmsg",
	},
};

static int pmic_glink_probe(struct platform_device *pdev)
{
	const unsigned long *match_data;
	struct pdr_service *service;
	struct pmic_glink *pg;
	bool router;
	int ret;

	pg = devm_kzalloc(&pdev->dev, sizeof(*pg), GFP_KERNEL);
	if (!pg)
		return -ENOMEM;

	dev_set_drvdata(&pdev->dev, pg);

	pg->dev = &pdev->dev;

	INIT_LIST_HEAD(&pg->clients);
	INIT_LIST_HEAD(&pg->node);
	spin_lock_init(&pg->client_lock);
	mutex_init(&pg->state_lock);
	INIT_WORK(&pg->populate_work, pmic_glink_populate_work);

	if (of_property_read_string(pdev->dev.of_node, "qcom,pmic-glink-channel",
				    &pg->channel))
		pg->channel = PMIC_GLINK_ROUTER_CHANNEL;
	router = !strcmp(pg->channel, PMIC_GLINK_ROUTER_CHANNEL);

	match_data = (unsigned long *)of_device_get_match_data(&pdev->dev);
	if (!match_data)
		return -EINVAL;

	/* Only the router channel carries the UCSI/altmode services. */
	pg->client_mask = router ? *match_data : 0;

	scoped_guard(mutex, &__pmic_glink_lock) {
		struct pmic_glink *other;

		list_for_each_entry(other, &pmic_glink_list, node)
			if (!strcmp(other->channel, pg->channel))
				return dev_err_probe(&pdev->dev, -EBUSY,
						     "%s already handled by %s\n",
						     pg->channel, dev_name(other->dev));
	}

	pg->wq = alloc_ordered_workqueue("pmic_glink_%s", WQ_HIGHPRI | WQ_FREEZABLE,
					 router ? "rtr" : "log");
	if (!pg->wq)
		return -ENOMEM;

	if (router) {
		pg->pdr = pdr_handle_alloc(pmic_glink_pdr_callback, pg);
		if (IS_ERR(pg->pdr)) {
			ret = dev_err_probe(&pdev->dev, PTR_ERR(pg->pdr),
					    "failed to initialize pdr\n");
			goto out_destroy_wq;
		}
	} else {
		/* no protection domain to track: the channel alone gives state */
		pg->pdr = NULL;
		pg->pdr_state = SERVREG_SERVICE_STATE_UP;
	}

	if (pg->client_mask & BIT(PMIC_GLINK_CLIENT_UCSI)) {
		ret = pmic_glink_add_aux_device(pg, &pg->ucsi_aux, "ucsi", "qcom,ucsi-glink");
		if (ret)
			goto out_release_pdr_handle;
	}
	if (pg->client_mask & BIT(PMIC_GLINK_CLIENT_ALTMODE)) {
		struct device_node *service = of_get_compatible_child(pdev->dev.of_node,
								    "qcom,altmode-glink");
		bool has_service = of_device_is_available(service);

		of_node_put(service);
		ret = pmic_glink_add_aux_device(pg, &pg->altmode_aux, "altmode",
				has_service ? "qcom,altmode-glink" : "qcom,ucsi-glink");
		if (ret)
			goto out_release_ucsi_aux;
	}
	if (pg->client_mask & BIT(PMIC_GLINK_CLIENT_BATT)) {
		ret = pmic_glink_add_aux_device(pg, &pg->ps_aux, "power-supply",
						"qcom,battery-charger");
		if (ret)
			goto out_release_altmode_aux;
	}

	if (pg->pdr) {
		service = pdr_add_lookup(pg->pdr, "tms/servreg", "msm/adsp/charger_pd");
		if (IS_ERR(service)) {
			ret = dev_err_probe(&pdev->dev, PTR_ERR(service),
					    "failed adding pdr lookup for charger_pd\n");
			goto out_release_aux_devices;
		}
	}

	mutex_lock(&__pmic_glink_lock);
	list_add_tail(&pg->node, &pmic_glink_list);
	mutex_unlock(&__pmic_glink_lock);

	return 0;

out_release_aux_devices:
	if (pg->client_mask & BIT(PMIC_GLINK_CLIENT_BATT))
		pmic_glink_del_aux_device(pg, &pg->ps_aux);
out_release_altmode_aux:
	if (pg->client_mask & BIT(PMIC_GLINK_CLIENT_ALTMODE))
		pmic_glink_del_aux_device(pg, &pg->altmode_aux);
out_release_ucsi_aux:
	if (pg->client_mask & BIT(PMIC_GLINK_CLIENT_UCSI))
		pmic_glink_del_aux_device(pg, &pg->ucsi_aux);
out_release_pdr_handle:
	if (pg->pdr)
		pdr_handle_release(pg->pdr);
out_destroy_wq:
	destroy_workqueue(pg->wq);

	return ret;
}

static void pmic_glink_remove(struct platform_device *pdev)
{
	struct pmic_glink *pg = dev_get_drvdata(&pdev->dev);

	scoped_guard(mutex, &__pmic_glink_lock)
		list_del_init(&pg->node);

	if (pg->pdr)
		pdr_handle_release(pg->pdr);

	cancel_work_sync(&pg->populate_work);
	of_platform_depopulate(&pdev->dev);

	if (pg->client_mask & BIT(PMIC_GLINK_CLIENT_BATT))
		pmic_glink_del_aux_device(pg, &pg->ps_aux);
	if (pg->client_mask & BIT(PMIC_GLINK_CLIENT_ALTMODE))
		pmic_glink_del_aux_device(pg, &pg->altmode_aux);
	if (pg->client_mask & BIT(PMIC_GLINK_CLIENT_UCSI))
		pmic_glink_del_aux_device(pg, &pg->ucsi_aux);

	destroy_workqueue(pg->wq);
}

/*
 * The battery service is handled by the downstream qti_battery_charger
 * platform driver (child node "qcom,battery-charger"), as on msm-5.15, so no
 * "power-supply" auxiliary device is created for the upstream qcom_battmgr.
 */
static const unsigned long pmic_glink_kalama_client_mask = BIT(PMIC_GLINK_CLIENT_ALTMODE) |
							   BIT(PMIC_GLINK_CLIENT_UCSI);

static const struct of_device_id pmic_glink_of_match[] = {
	{ .compatible = "qcom,pmic-glink", .data = &pmic_glink_kalama_client_mask },
	{}
};
MODULE_DEVICE_TABLE(of, pmic_glink_of_match);

static struct platform_driver pmic_glink_driver = {
	.probe = pmic_glink_probe,
	.remove = pmic_glink_remove,
	.driver = {
		.name = "qcom_pmic_glink",
		.of_match_table = pmic_glink_of_match,
	},
};

static bool pmic_glink_is_instance_dev(struct device *dev)
{
	return dev->driver == &pmic_glink_driver.driver;
}

static int pmic_glink_init(void)
{
	int ret;

	ret = platform_driver_register(&pmic_glink_driver);
	if (ret < 0)
		return ret;

	ret = register_rpmsg_driver(&pmic_glink_rpmsg_driver);
	if (ret < 0) {
		platform_driver_unregister(&pmic_glink_driver);
		return ret;
	}

	return 0;
}
module_init(pmic_glink_init);

static void pmic_glink_exit(void)
{
	unregister_rpmsg_driver(&pmic_glink_rpmsg_driver);
	platform_driver_unregister(&pmic_glink_driver);
}
module_exit(pmic_glink_exit);

MODULE_DESCRIPTION("Qualcomm PMIC GLINK driver");
MODULE_LICENSE("GPL");
