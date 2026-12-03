
# VDR on Odroid (Armbian)

Setup of a VDR with HW video decoding on the Odroid M1 (Rockchip RK3566) with the output plugin
[softhddevice-drm-gles](https://github.com/rellla/vdr-plugin-softhddevice-drm-gles).
The homectld acts as remote control of the VDR via the osd2web plugin, see [configuration](doc/configuration.md#vdr).

---

## Odroid N2+

softhddevice-drm-gles does not run on the N2+ (Amlogic). The only way to get a VDR with HW decoding there is
Ubuntu 20.04 with the 4.9 kernel and its old drivers.

---

## Odroid M1

### VDR user

```
groupadd -g 666 vdr
useradd -u 666 -g vdr -m -s /bin/false vdr
usermod -aG dialout,cdrom,audio,video,plugdev vdr
```

When the VDR folders are taken over from an existing system, fix the owner afterwards:
```
chown -R vdr:vdr /var/cache/vdr/ /etc/vdr /var/lib/vdr /usr/lib/vdr /usr/share/vdr /srv/vdr
```

### Dependencies

```
apt -y install fonts-open-sans libdrm-dev libgles2-mesa-dev libegl1-mesa-dev libgbm-dev libavcodec-dev libavfilter-dev \
   libasound2-dev libfreetype6-dev libglm-dev pkg-config make gettext
```

### Patched FFmpeg

The FFmpeg of the distribution lacks the V4L2 request API and DRM prime support needed for the HW decoder of the RK356X.
The script in `contrib/` builds FFmpeg with the LibreELEC patches and installs it to `/usr/local`.
It works in the current directory, so call it in an empty one:

```
mkdir -p ~/source/ffmpeg-patch
cd ~/source/ffmpeg-patch
~/source/homectld/contrib/build-ffmpeg-patched-for-vdr-softhddevice-drm-gles-on-rk356x-chip--armbian-26.04.sh
```

For Armbian 24.04 use the script `...--armbian-24.04.sh`. The LibreELEC patch for the HEVC `sps_st_rps` control is
left out since it needs a kernel patch (missing in the Armbian kernel).

### Build the plugin

Build it against the patched FFmpeg in `/usr/local`:

```
mkdir -p ~/source/PLUGINS
cd ~/source/PLUGINS
git clone https://github.com/rellla/vdr-plugin-softhddevice-drm-gles.git
cd vdr-plugin-softhddevice-drm-gles
PKG_CONFIG_PATH=/usr/local/lib/pkgconfig make -s
make -s install
```

**Disable the deinterlacer** in the setup menu of the plugin! Without a kernel patch there is no deinterlacer
device, with the deinterlacer enabled the plugin crashes on the SD and HD channels of the private broadcasters.
Check with:

```
v4l2-ctl --list-devices
```
it shows no deinterlacer device.

### Channel logos

As described here: https://github.com/horchi/vdrOnOdroidN2Plus
