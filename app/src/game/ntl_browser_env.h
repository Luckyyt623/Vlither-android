#ifndef NTL_BROWSER_ENV_H
#define NTL_BROWSER_ENV_H

/* Makes every request to NTL look like it comes from Chrome on Android
 * running slither.io in a browser tab. Used by ntl_tags.c and ntl_team.c.
 * Do NOT add Accept-Encoding to plain HTTP requests: mongoose cannot
 * decompress gzip/br responses. */

#define NTL_UA                                                              \
  "Mozilla/5.0 (Linux; Android 10; K) AppleWebKit/537.36 (KHTML, like "     \
  "Gecko) Chrome/131.0.0.0 Mobile Safari/537.36"

#define NTL_CH_HDRS                                                         \
  "sec-ch-ua: \"Google Chrome\";v=\"131\", \"Chromium\";v=\"131\", "        \
  "\"Not_A Brand\";v=\"24\"\r\n"                                            \
  "sec-ch-ua-mobile: ?1\r\n"                                                \
  "sec-ch-ua-platform: \"Android\"\r\n"

/* fetch()/XHR from the slither.io page to ntl-slither.com */
#define NTL_HTTP_HDRS                                                       \
  "User-Agent: " NTL_UA "\r\n"                                              \
  "Origin: https://slither.io\r\n"                                          \
  "Referer: https://slither.io/\r\n"                                        \
  "Accept-Language: en-US,en;q=0.9\r\n" NTL_CH_HDRS                         \
  "Sec-Fetch-Site: cross-site\r\n"                                          \
  "Sec-Fetch-Mode: cors\r\n"                                                \
  "Sec-Fetch-Dest: empty\r\n"

/* new WebSocket() from the slither.io page (mongoose adds Host, Upgrade,
 * Connection, Sec-WebSocket-Key/Version itself) */
#define NTL_WS_HDRS                                                         \
  "Origin: https://slither.io\r\n"                                          \
  "User-Agent: " NTL_UA "\r\n"                                              \
  "Pragma: no-cache\r\n"                                                    \
  "Cache-Control: no-cache\r\n"                                             \
  "Accept-Encoding: gzip, deflate\r\n"                                      \
  "Accept-Language: en-US,en;q=0.9\r\n"

#endif
