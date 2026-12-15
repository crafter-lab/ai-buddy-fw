# Patio feed on the launcher

Enable CONFIG_AB_PATIO_FEED in menuconfig for a fresh build, or pass
`-DAB_PATIO_FEED=ON` to idf.py. The public and overlay Phase C images enable it.
Polling starts after Wi-Fi connects and the owner has provisioned a token.

Generate a dedicated device token on the Patio Me page. On the launcher's USB
serial console, with local echo and transcript recording disabled, enter
`patio token <64 hex characters>` followed by Return. The launcher saves the
token and enable flag in nvs_ext under patio_tok and patio_on. The console
reports success. `patio status` shows whether a token is configured.
`patio clear` disables polling and removes the local token. Revoke the
credential on the Me page to invalidate it on the server.

The launcher reads /api/device/feed over HTTPS approximately once a minute.
Green means busy, amber means waiting, and gray means idle. A white badge
above a Patio bot indicates unread DMs. Its office shows the unread count.
The Patio count shows posts that need the owner's attention.
