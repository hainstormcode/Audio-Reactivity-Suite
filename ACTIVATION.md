# Activation: once online, then offline for good

lyricVST and audioLAB ask for the activation code from the purchase **once**,
check it online **once**, and from then on never contact anything again: no
periodic checks, no expiry, no "phone home", and they keep working even if the
activation server is gone for good.

This page is the design (why it works this way), the setup (what you do once),
and the operations (support tasks). The code:

| | |
|---|---|
| `activation/config.json` | What the build needs: the server's address, the public key(s), where to buy each product |
| `activation/server/` | The activation server and its admin tool (Node.js 18+, no dependencies) |
| `Source/Licence.*` | The plug-in's side: checking and keeping the licence, the one online request |
| `Source/ActivationPanel.*` | The "Activate lyricVST" screen over the editor |

## What the buyer sees

1. They buy lyricVST on your website and receive an **activation code**, like
   `LYRC-7K2QD-X4M9P-A0RTB-ZW3HN` (audioLAB codes start with `ALAB`).
2. Until then lyricVST is a **demo**: everything works, but exported videos
   carry a diagonal "lyricVST by hainstorm" watermark across the whole frame
   and use the default export settings (Full HD in the project's frame shape,
   30 fps, 20 Mbps, MP4). The export page shows this and has an **Activate...**
   button (the app also has Help > Activate lyricVST...).
3. On the **Activate lyricVST** screen they paste the code and click
   **Activate**. That sends one HTTPS request.
4. Done. lyricVST says "lyricVST is activated for Jane Doe. Thank you!", exports
   without the watermark with every setting, and never asks again on that
   computer: VST3, AU and app alike, online or offline, this year or in twenty
   years.

Other cases:
- **A second computer:** they type the same code there (each code allows a
  few activations: 5 by default), **or** copy their licence file
  (`~/Library/Hainstorm/LyricVST/lyricVST.licence` on the Mac,
  `%APPDATA%\Hainstorm\LyricVST\lyricVST.licence` on Windows) and choose
  **Use a licence file...** on the new computer (or drop the file on the
  activation screen): no internet needed.
- **A computer that is never online:** you send them a licence file
  (`node admin.mjs licence <code>`), which they load the same way.
- **Reinstalling:** the licence is kept with their presets, not with the
  program, so uninstalling and reinstalling (or updating) keeps it.
- **A typo, a used-up or refunded code:** the activation screen shows the
  server's explanation ("That code is for audioLAB, not lyricVST.", "That code
  has been activated 5 times, the most allowed. Contact ...").
- The app's **About** box shows who the copy is licensed to.

## How it works

```
 your shop ──code──► buyer ──code (once, HTTPS)──► activation server
                                                   │ checks the code, counts it,
                                                   │ signs a licence with the
                                                   ▼ PRIVATE key (never leaves it)
 plug-in ◄──────────────── licence file ───────────┘
   │ keeps it; every start checks the signature with the PUBLIC key built
   └ into the plug-in. Nothing else, ever: no network, no clock, no computer ID.
```

- **Signatures, not secrets.** The server signs each licence with an
  **Ed25519** private key. The plug-in carries only the public key, which can
  check a signature but not make one, so knowing everything inside the plug-in
  does not let anyone make licences. (Checked with
  [Monocypher](https://monocypher.org), a small audited library, fetched by
  CMake like JUCE.)
- **A licence file** is a small JSON file:

  ```json
  {
      "about": "lyricVST licence. Keep a copy: it activates lyricVST on your computers, offline, for good.",
      "payload": "eyJ2IjoxLCJwcm9kdWN0IjoibHlyaWN2c3QiLC...",
      "signature": "k4Jt0m...(64 bytes, base64)"
  }
  ```

  `payload` is base64 of `{"v":1,"product":"lyricvst","id":"...","licensee":"Jane Doe","email":"jane@example.com","issued":"2026-09-29"}`,
  and `signature` signs exactly those bytes. The plug-in accepts the file when
  the signature matches one of its public keys and `product` is its own. That
  is the whole check.
- **The same code always gives the same licence file** (its date is the
  code's first activation), so a buyer's copies are identical everywhere.
- **Where it is kept:** beside the presets, per user:
  `<user library>/Hainstorm/<product>/<product>.licence`. A licence put in the
  same place in the all-users folder (`/Library/Hainstorm/...`,
  `C:\ProgramData\Hainstorm\...`) works for every user of the computer (useful
  for studios and schools).
- **The demo** (`Source/DemoExport.h`): before activation everything works,
  but `DemoExport::limit` (applied in `LyricVSTAudioProcessor::armDawExport`,
  where every export starts, in a DAW and in the app) replaces the export
  settings with the defaults and adds the watermark, which the exporter draws
  over every frame. The export page shows the defaults greyed out; the
  destination and Render Effort stay free. Activating lifts both at once.

### Choices, and why

- **Not locked to the computer.** Licences name the buyer but not the machine.
  Machine locking needs a hardware fingerprint, and fingerprints change (a new
  disk, a Windows reinstall, a logic board repair, a JUCE update changing how
  it computes the ID); every change would mean going online again, which breaks
  the promise of "never again". Instead:
  - each licence shows **who it belongs to** (in the app's About box, and in
    the file), which discourages casual sharing;
  - each **code** only activates a few times (`ACTIVATION_MAX`), so a code
    posted online stops working quickly, and you can see where it was used
    (`admin.mjs show`);
  - a refunded or leaked code can be **revoked**: it activates nothing more.
- **What revoking cannot do:** switch off a copy that is already activated.
  That is the direct price of "never checks again", and the right trade for
  the buyers who paid.
- **Honest limits:** any check inside a program can be removed by someone
  determined to crack it. This system keeps honest buyers honest and makes
  sharing awkward; it does not try to stop crackers, and nothing affordable
  would. Don't spend time on obfuscation.

## Setting it up

### 1. Make the signing key (once, ever)

```sh
cd activation/server
node admin.mjs keygen
```

This writes the private key to `activation/server/data/signing-key.pem` and
adds its public key to `activation/config.json`. From now on every build
**asks for activation** (see step 4).

The private key is the one thing to protect:
- **Back it up** somewhere safe and offline (a password manager, an encrypted
  USB stick). `data/` is in `.gitignore`: never commit it.
- **If it leaks,** anyone can make licences. Make a new key (`keygen` in a new
  data folder), add its public key to `publicKeys` (keep the old one so
  existing buyers' licences still work), and move the server to the new key.
  Remove the old public key from future builds only if you accept that people
  with old licences must re-activate.
- **If it is lost,** existing licences keep working forever (they are already
  signed), but you cannot sign new ones for existing builds: make a new key
  and ship an update that includes its public key.

### 2. Run the server

It is one Node.js process with a data folder (the key and `codes.json`, the
codes and their activations). Any of these works:

- **A small VPS** (any provider, the cheapest size): install Node.js 18+, copy
  `activation/server/` including `data/`, and run it behind
  [Caddy](https://caddyserver.com) for HTTPS:

  ```
  # /etc/caddy/Caddyfile
  activate.yourdomain.com {
      reverse_proxy localhost:8787
  }
  ```

  ```ini
  # /etc/systemd/system/activation.service
  [Unit]
  Description=lyricVST / audioLAB activation
  After=network.target

  [Service]
  WorkingDirectory=/opt/activation
  ExecStart=/usr/bin/node server.mjs
  Environment=ACTIVATION_TRUST_PROXY=1
  Environment=ACTIVATION_SUPPORT=support@yourdomain.com
  Environment=ACTIVATION_ADMIN_TOKEN=<a long random string: openssl rand -hex 32>
  Restart=always
  User=activation

  [Install]
  WantedBy=multi-user.target
  ```

- **A hosting platform** with a persistent disk (Render, Fly.io, Railway...):
  start command `node server.mjs`, mount the disk and point `ACTIVATION_DATA`
  at it, and set the variables below. The platform provides HTTPS.

| Variable | Meaning |
|---|---|
| `PORT` | Port to listen on (default 8787) |
| `ACTIVATION_DATA` | The data folder (default `activation/server/data`) |
| `ACTIVATION_SUPPORT` | How buyers reach you, used in error messages |
| `ACTIVATION_MAX` | Activations per code (default 5) |
| `ACTIVATION_RATE` | Attempts per minute from one address (default 10) |
| `ACTIVATION_ADMIN_TOKEN` | Enables `POST /v1/codes` for your shop |
| `ACTIVATION_TRUST_PROXY` | `1` behind a reverse proxy |

**Back up `codes.json`** regularly (it is small): it is the record of who
bought what. If the server is ever down, only *new* activations wait;
everyone already activated is unaffected.

### 3. Tell the build where it is

In `activation/config.json` (commit it: nothing in it is secret):

```json
{
    "activationUrl": "https://activate.yourdomain.com/v1/activate",
    "purchaseUrls": {
        "lyricVST": "https://yourdomain.com/lyricvst",
        "audioLAB": "https://yourdomain.com/audiolab"
    },
    "publicKeys": ["(written by keygen)"]
}
```

The purchase URL becomes a "Buy lyricVST" link on the activation screen
(leave it empty for none).

### 4. Build

Nothing changes: `./build-mac.sh` and `build-windows.ps1` print
**Activation: required** once `config.json` has a key. CMake's
`LYRICVST_ACTIVATION` option decides:

- `AUTO` (default): required when `config.json` has a public key, except in
  test builds (`LYRICVST_BUILD_TESTS=ON`), which never ask;
- `ON`: required, and CMake stops if the key or the https:// address is missing;
- `OFF`: never asks (a build for yourself; never ship one).

Your own copy asks for activation too: make yourself a code
(`node admin.mjs create lyricvst`) and activate it like a buyer.

### 5. Connect your shop

Pick whichever your shop supports:

- **A list of codes, made in advance.** Many shops can hand out one key per
  sale from a list you upload (WooCommerce licence plugins, Payhip, SendOwl,
  FastSpring, Shopify apps...):

  ```sh
  node admin.mjs create lyricvst 500 --csv lyricvst-codes.csv
  ```

  Upload the file; top it up before it runs out.
- **A webhook.** When an order is paid, your shop (or a small script it calls)
  asks the server for a code and puts it in the receipt email:

  ```
  POST https://activate.yourdomain.com/v1/codes
  Authorization: Bearer <ACTIVATION_ADMIN_TOKEN>
  {"product": "lyricvst", "order": "1042", "email": "jane@example.com", "name": "Jane Doe"}
  -> {"code": "LYRC-..."}
  ```

  The same `order` always gets the same code, so a retried webhook is
  harmless. The name and email end up in the buyer's licence.
- **The shop's own licence keys** (Gumroad, Lemon Squeezy and Paddle make their
  own): the plan is one small addition to `activate()` in `server.mjs`: when a
  code is not in `codes.json`, ask the shop's licence API whether it is a
  valid, unrefunded key for this product (Gumroad:
  `POST https://api.gumroad.com/v2/licenses/verify`; Lemon Squeezy:
  `POST https://api.lemonsqueezy.com/v1/licenses/validate`), and if so add it to
  `codes.json` (with the buyer's name and email from the answer) and carry on
  as usual. Not built yet, because it depends on which shop you choose.

## Support tasks

Run these where the server's data folder is (`ACTIVATION_DATA` if not the
default):

```sh
node admin.mjs list [lyricvst|audiolab]   # every code, activations, revoked or not
node admin.mjs show LYRC-...              # one code: buyer, order, where and when it was activated
node admin.mjs reset LYRC-...             # "I ran out of activations": forget them
node admin.mjs revoke LYRC-...            # refund or leaked code: no more activations
node admin.mjs restore LYRC-...           # undo revoke
node admin.mjs licence LYRC-... --out jane.licence   # a licence file for someone never online
node admin.mjs verify jane.licence        # is this licence genuine?
```

Codes are forgiving to type: any case, spaces or dashes anywhere, `O` for `0`
and `I` or `L` for `1`.

## The server's API

`POST /v1/activate` (the plug-in's one request)

```
{"product": "lyricvst", "code": "LYRC-...", "computer": "Jane's MacBook Pro", "version": "2.0.0"}
200 {"licence": {...licence file...}}
400 / 403 / 404 / 429 {"error": "A sentence the activation screen shows as it is."}
```

The server records the time, the computer's name and the version with each
activation (for support), not the IP address.

`POST /v1/codes` (your shop; needs the admin token): see step 5.
`GET /health`: `{"ok": true}` for uptime monitors.

## Testing

- `cd activation/server && npm test`: the server and admin tool (codes,
  licences, limits, revoking, the shop endpoint, rate limiting), in a
  temporary folder.
- With `LYRICVST_BUILD_TESTS=ON`, CTest also runs `LyricVSTLicenceChecks`
  (licence signatures, tampering, other products, keeping the licence, the
  activation screen covering the editor until a licence is installed) and,
  when Node.js is installed, `ActivationServerChecks` and
  `LyricVSTActivationEndToEnd` (the plug-in's own code activating against a
  real server: refusals explained, activation, the editor opening, the
  licence still working with the server gone, cancelling mid-request).

## Before the first release

- [ ] `keygen` run, private key backed up offline
- [ ] Server running on HTTPS, `ACTIVATION_SUPPORT` and `ACTIVATION_ADMIN_TOKEN` set, backups of `data/` scheduled
- [ ] `activation/config.json` has `activationUrl` and the purchase URLs, committed
- [ ] Shop delivers codes (a list or the webhook)
- [ ] A test purchase activated on a Mac and on Windows, in the app and in a DAW
- [ ] The build log says **Activation: required**

## Known limits

- **Sandboxed hosts** (GarageBand, for example) give plug-ins their own
  private copy of the user folders, so the plug-in there does not see the
  licence the app saved: the buyer activates once more inside that host
  (another activation of the same code), or loads the licence file there.
- Builds without a public key in `config.json` (and test builds) are never
  demos: there would be nothing to activate them with. To see the demo before
  your server exists, run `keygen` and put any `https://` address in
  `activationUrl`, then build.
