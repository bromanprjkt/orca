/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef ORCA_TOPAZ_STORAGE_LOG_H
#define ORCA_TOPAZ_STORAGE_LOG_H

/* Select storage supplier failures. Never copy the full kernel log or
 * repeat our own excerpts into the bounded diagnostic cache.
 */
static inline int topaz_storage_log_match(const char *line)
{
	static const char * const devices[] = {
		"4804000.ufshc", "4807000.ufsphy", "c600000.apps-smmu",
		"rpm-glink", "f111000.mailbox", "4480000.interconnect",
		"1880000.interconnect", "1900000.interconnect",
	};
	unsigned int i;

	if (!line || strstr(line, "ORCA ") ||
	    !(strstr(line, "error") || strstr(line, "failed") ||
	      strstr(line, "Failed") || strstr(line, "deferred probe")))
		return 0;
	for (i = 0; i < sizeof(devices) / sizeof(devices[0]); i++)
		if (strstr(line, devices[i]))
			return 1;
	return 0;
}

#endif
