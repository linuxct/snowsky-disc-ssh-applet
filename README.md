<p align="center">
  <img src="icon.png" alt="Disc SSH icon" width="128" height="128">
</p>
<h1 align="center">Disc SSH</h1>

Install [Dropbear](https://matt.ucc.asn.au/dropbear/dropbear.html) on the SNOWSKY DISC from a microSD card. Tested on firmware 2.73. No flashing required.

## Install

1. Download [disc-ssh.zip](https://github.com/linuxct/snowsky-disc-ssh-applet/releases/latest/download/disc-ssh.zip) from the latest [GitHub release](https://github.com/linuxct/snowsky-disc-ssh-applet/releases/latest) and extract it onto the card. Choose `disc-ssh.zip` under **Assets**, not **Source code (zip)**.
2. Copy your **public** Ed25519 key (usually `~/.ssh/id_ed25519.pub`) to `disc-ssh/owner.pub`, beside `app.json`. Never copy your private key.
3. Open `disc-ssh` in the DISC's file browser, install the app and launch it.
4. Select **Install SSH**, check your owner key fingerprint and confirm. Return to the player and connect to Wi-Fi.

Use **VOL+ / VOL−** to move and **PLAY** to select. Hold a volume button to scroll. Confirmations start on **Cancel**. Tapping an action highlights it; only **PLAY** confirms. After 30 seconds without a choice the app exits.

Upgrading from `DiscSSH/`? Remove the old launcher entry before installing from `disc-ssh/`. The DISC registers apps by path. Removing the entry does not delete your installed SSH keys.

```sh
ssh -p 2222 root@<disc-ip>
```

This grants full root access on all network interfaces. Passwords and forwarding are disabled. **Owner key** shows the full SHA-256 fingerprint of the public key authorized to sign in. To compare before installing:

```sh
awk '{print $2}' ~/.ssh/id_ed25519.pub | base64 -d | sha256sum
```

## Restart or remove

Dropbear and its keys stay in `/usr/data/disc-ssh`. **On stock firmware, reopen the app and choose Start SSH after each reboot.** You can remove `owner.pub` from the card after installation. **Host key** shows the DISC’s own fingerprint.

Choose **Remove SSH** and confirm to stop SSH and delete both installed keys. Removing the launcher entry alone won't do this. To change keys, remove SSH first, then install again.

## Screenshots

![Disc SSH LVGL screens in QEMU: key setup, installation, owner and host fingerprints, connection help, startup and removal](previews/pages.png)

## Build

On Linux, use the [Ingenic `mips-gcc720-glibc229` toolchain](https://github.com/ballaswag/k1-discovery/releases/download/1.0.0/mips-gcc720-glibc229.tar.gz) with `mips-linux-gnu-gcc` on your `PATH`. You'll also need Make, CMake, Git, curl, tar, bzip2, zip, unzip, squashfs-tools and Python with FontTools.

```sh
make -j4
```

The build uses pinned Dropbear and [SDCR](https://github.com/linuxct/snowsky-disc-custom-recovery) UI sources, FiiO’s LVGL SDK, Nunito fonts and [firmware 2.73](https://github.com/linuxct/snowsky-disc-firmware-archive/releases/tag/2.73). Output: `disc-ssh.zip`.

Optional: `make boot` builds a **modified 2.73 rootfs** with a startup script for the matching Dropbear build. This is not an OTA ZIP. It does not flash your device. Stock firmware updates can replace the script.

GitHub Actions builds the app on pushes to `main`. Pushing a version tag such as `v0.1.0` publishes `disc-ssh.zip` and `disc-ssh.zip.sha256` to GitHub Releases.

## License

Disc SSH is licensed under the [GNU Affero General Public License v3.0 (AGPL-3.0)](LICENSE). Dropbear retains its own license, included in the ZIP as `Dropbear-LICENSE`.
