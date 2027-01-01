#! /bin/sh
#
# Makes a system for an x86-64 computer that is nothing but one program of gamp: a kernel, a small program that it starts first,
# and the application with what it needs of this computer's libraries. No login, no desktop, no package manager.
#
#   scripts/build-system-image.sh [NAME]     an example of build/release-ftlc: TechStack if none is given, or NewYear2027
#
# In dist/system-image/NAME are then
#   run.sh         starts it in a window here, in a virtual machine: needs qemu-system-x86, and /dev/kvm to be quick
#   BOOTX64.EFI    the same as one file for a real computer: copy it to EFI/BOOT/BOOTX64.EFI on a USB stick with a FAT file
#                  system, and start the computer from that. Secure Boot has to be off, and the graphics Intel's.
#   vmlinuz, system.zst   of which both are made
#
# Nothing of the computer's disks is used or changed: all is in memory. It turns the computer off when the program ends.
# KERNEL_WORDS are more words for the kernel in BOOTX64.EFI. The kernel is this computer's, by "apt-get download" if /boot is not to be read. MODULES names other drivers.
# Needs python3, binutils, a C compiler, zstd, cpio, and grub-common with grub-efi-amd64-bin for BOOTX64.EFI.

set -e

rootdir=`dirname $(dirname $(readlink -f $0))`
name=${1:-TechStack}
app=$rootdir/build/release-ftlc/examples/$name
ftlc=$rootdir/ftlc/build/bin/ftlc
out=$rootdir/dist/system-image/$name
work=$rootdir/build/system-image
tree=$work/$name
release=`uname -r`

for need in $app $ftlc ; do
    [ -x $need ] || { echo "ERROR: there is no $need, build the preset release-ftlc first" ; exit 1 ; }
done
rm -rf $tree
mkdir -p $tree $out
python3 $rootdir/system-image/collect.py $tree $app $ftlc \
    ${MODULES:-virtio-gpu virtio_input i915 hid-generic usbhid hid_multitouch i2c_hid_acpi intel_lpss_pci psmouse}
$ftlc -O2 -w -static $rootdir/system-image/init.c -o $tree/init
# ftlc exports no function with the name of one of its own library, and this has to be called ioctl.
${CC:-cc} -O2 -w -shared -fPIC -fvisibility=hidden $rootdir/system-image/opaque.c -o $tree/usr/lib/opaque.so

# What the program reads: fonts, and its pictures
share=$tree/usr/share/gamp
mkdir -p $share/demos/images $tree/usr/share/fonts/truetype/lato
cp -r $rootdir/resources/fonts $share/
case $name in
    NewYear2027) pictures=newyear2027 weights=Light ;;
    TechStack)   pictures=techstack weights="Regular Black" ;;
    *)           pictures= weights= ; cp -r $rootdir/resources/demos $share/ ;;
esac
[ -z "$pictures" ] || cp -r $rootdir/resources/demos/images/$pictures $share/demos/images/
for weight in $weights ; do
    cp /usr/share/fonts/truetype/lato/Lato-$weight.ttf $tree/usr/share/fonts/truetype/lato/ 2>/dev/null || true
done
# Whoever gets the image gets the licenses.
mkdir -p $tree/usr/share/doc
cp $rootdir/COPYING $tree/usr/share/doc/gamp.txt
for package in libsdl2-2.0-0 libgl1-mesa-dri libc6 linux-image-$release fonts-lato ; do
    [ ! -e /usr/share/doc/$package/copyright ] || cp -L /usr/share/doc/$package/copyright $tree/usr/share/doc/$package.txt
done

if [ -r /boot/vmlinuz-$release ] ; then
    cp /boot/vmlinuz-$release $out/vmlinuz
elif [ ! -e $out/vmlinuz ] || [ "`cat $work/kernel 2>/dev/null`" != "$release" ] ; then
    ( cd $work && rm -rf kernel-package && mkdir kernel-package && cd kernel-package &&
      apt-get download linux-image-$release && dpkg-deb -x *.deb . && cp boot/vmlinuz-$release $out/vmlinuz )
    rm -rf $work/kernel-package
fi
echo $release >$work/kernel
( cd $tree && find . | LC_ALL=C sort | cpio -o -H newc -R 0:0 --quiet ) | zstd -q -19 -T0 -f -o $out/system.zst

cat >$out/run.sh <<'EOF'
#! /bin/sh
# In a window; with words, they are given to the kernel: "measure" tells how long it took, "stay" leaves it on at the end.
cd "`dirname $0`"
exec qemu-system-x86_64 -accel kvm -accel tcg -cpu max -smp ${CPUS:-4} -m ${MEMORY:-1024} -kernel vmlinuz -initrd system.zst \
    -append "console=ttyS0 quiet loglevel=3 panic=1 $*" -nodefaults -device virtio-gpu-gl-pci,xres=${WIDTH:-1280},yres=${HEIGHT:-800} \
    -device virtio-keyboard-pci -device virtio-tablet-pci -display ${DISPLAY_BY:-gtk,gl=on} -serial stdio -no-reboot
EOF
chmod +x $out/run.sh

if command -v grub-mkstandalone >/dev/null && [ -d /usr/lib/grub/x86_64-efi ] ; then
    printf 'set timeout=0\nlinux (memdisk)/vmlinuz quiet loglevel=3 panic=10 '"$KERNEL_WORDS"'\ninitrd (memdisk)/system.zst\nboot\n' >$work/grub.cfg
    grub-mkstandalone -O x86_64-efi -o $out/BOOTX64.EFI --modules="linux memdisk tar normal efi_gop all_video" --locales= --themes= --fonts= \
        boot/grub/grub.cfg=$work/grub.cfg vmlinuz=$out/vmlinuz system.zst=$out/system.zst
else
    echo "build-system-image: no BOOTX64.EFI, as grub-efi-amd64-bin is not installed"
fi
rm -rf $tree
( cd $out && ls -l vmlinuz system.zst BOOTX64.EFI 2>/dev/null | awk '{printf "%6.1f MB  %s\n", $5 / 1000000, $NF}' )
echo "build-system-image: $out/run.sh starts it here"
