#ifndef _SOC_MULTI_COMPAT_H
#define _SOC_MULTI_COMPAT_H
#ifndef SOC_SINGLE_MULTI_EXT
struct soc_multi_mixer_control {
	int min, max, platform_max, count;
	unsigned int reg, rreg, shift, rshift, invert;
};
static inline int snd_soc_info_multi_ext(struct snd_kcontrol *kcontrol,
		struct snd_ctl_elem_info *uinfo)
{
	const struct soc_multi_mixer_control *mc = (void *)kcontrol->private_value;
	int max = mc->platform_max ? mc->platform_max : mc->max;

	if (mc->count <= 0 || mc->count > ARRAY_SIZE(((struct snd_ctl_elem_value *)0)->value.integer.value))
		return -EINVAL;
	uinfo->type = max == 1 && !strnstr(kcontrol->id.name, " Volume", 30) ?
		SNDRV_CTL_ELEM_TYPE_BOOLEAN : SNDRV_CTL_ELEM_TYPE_INTEGER;
	uinfo->count = mc->count;
	uinfo->value.integer.min = 0;
	uinfo->value.integer.max = max;
	return 0;
}
#define SOC_SINGLE_MULTI_EXT(xname, xreg, xshift, xmax, xinvert, xcount, \
	xhandler_get, xhandler_put) \
{ .iface = SNDRV_CTL_ELEM_IFACE_MIXER, .name = xname, \
  .info = snd_soc_info_multi_ext, \
  .get = xhandler_get, .put = xhandler_put, \
  .private_value = (unsigned long)&(struct soc_multi_mixer_control) \
	{.reg = xreg, .shift = xshift, .rshift = xshift, .max = xmax, \
	 .count = xcount, .platform_max = xmax, .invert = xinvert} }
#endif
#endif
