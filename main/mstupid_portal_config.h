/*
 * SPDX-FileCopyrightText: 2026 MasterStupid
 * SPDX-License-Identifier: Apache-2.0
 *
 * Mstupid firmware central OTA & self-hosted Web Portal configuration.
 * Change MSTUPID_PORTAL_BASE_URL when deploying your own custom portal server.
 */
#pragma once

#define MSTUPID_BRAND_NAME "Mstupid"
#define MSTUPID_REPO_OWNER "MasterStupid"
#define MSTUPID_REPO_NAME "ms-metalio-4plus"

/* Primary OTA & Web Flasher origin served by GitHub Pages of this repository. */
#ifndef MSTUPID_OTA_PRIMARY_ORIGIN
#define MSTUPID_OTA_PRIMARY_ORIGIN "https://masterstupid.github.io/ms-metalio-4plus/"
#endif

/*
 * Secondary / self-hosted Web Portal origin.
 * Replace this URL (or override via -DMSTUPID_PORTAL_BASE_URL="\"https://your-domain/\"")
 * when you host your own OTA mirror / book-push portal server.
 */
#ifndef MSTUPID_PORTAL_BASE_URL
#define MSTUPID_PORTAL_BASE_URL "https://masterstupid.github.io/ms-metalio-4plus/ota/"
#endif

#define MSTUPID_OTA_MANIFEST_FILE "mstupid-s31-update.json"
#define MSTUPID_OTA_FEED_URL MSTUPID_OTA_PRIMARY_ORIGIN MSTUPID_OTA_MANIFEST_FILE
#define MSTUPID_OTA_FEED_FALLBACK_URL MSTUPID_PORTAL_BASE_URL MSTUPID_OTA_MANIFEST_FILE
