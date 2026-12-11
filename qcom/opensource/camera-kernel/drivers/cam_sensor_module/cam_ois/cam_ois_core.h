/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2017-2019, The Linux Foundation. All rights reserved.
 * Copyright (c) 2022 Qualcomm Innovation Center, Inc. All rights reserved.
 */
#ifndef _CAM_OIS_CORE_H_
#define _CAM_OIS_CORE_H_

#include <linux/cma.h>
#include "cam_ois_dev.h"

#define OIS_NAME_LEN 32

/**
 * @power_info: power setting info to control the power
 *
 * This API construct the default ois power setting.
 *
 * @return Status of operation. Negative in case of error. Zero otherwise.
 */
int32_t cam_ois_construct_default_power_setting(
	struct cam_sensor_power_ctrl_t *power_info);


int cam_ois_driver_cmd(struct cam_ois_ctrl_t *e_ctrl, void *arg);

/**
 * @o_ctrl: OIS ctrl structure
 *
 * This API handles the shutdown ioctl/close
 */
void cam_ois_shutdown(struct cam_ois_ctrl_t *o_ctrl);

struct completion *cam_ois_get_i3c_completion(uint32_t index);

/* Motorola OIS firmware download helpers (cam_ois_dw9781.c, cam_ois_dw9784.c, cam_ois_sem1217s.c) */
struct firmware;
int dw9781c_check_fw_download(struct camera_io_master *io_master_info,
	const uint8_t *fwData, uint32_t fwSize);
void dw9781_post_firmware_download(struct camera_io_master *io_master_info,
	const uint8_t *fwData, uint32_t fwSize);
int dw9784_check_fw_download(struct camera_io_master *io_master_info,
	const uint8_t *fwData, uint32_t fwSize);
void dw9784_post_firmware_download(struct camera_io_master *io_master_info);
int dw9784_check_if_download(struct camera_io_master *io_master_info);
int32_t sem1217s_fw_update(struct cam_ois_ctrl_t *o_ctrl, const struct firmware *fw);

/* Motorola OIS/AF drift compensation (CONFIG_MOT_DONGWOON_OIS_AF_DRIFT), used by cam_actuator */
int cam_ois_get_init_info(void);
int cam_ois_write_af_drift(uint32_t dac);

#endif
/* _CAM_OIS_CORE_H_ */
