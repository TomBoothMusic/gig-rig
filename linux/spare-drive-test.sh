#!/usr/bin/env bash
# Gig Rig: the test of linux/spare-drive.sh that CI runs (it is never run on the rig).
#
# It makes three pretend drives out of files, puts a small pretend system on the first, and proves
# that "Mark as good" copies it to the second, makes that copy able to start a computer, never
# writes to the first, and refuses every time something is not as it was at set-up.
#
#   sudo linux/spare-drive-test.sh
#
# Needs root (it mounts the pretend drives). Everything it makes is under one temporary folder.

# shellcheck disable=SC2034     # the checks below are run by "eval", which shellcheck can not see into
set -euo pipefail

[ "$(id -u)" -eq 0 ] || { echo "Run with sudo."; exit 1; }

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SCRIPT="$HERE/spare-drive.sh"
WORK="$(mktemp -d /tmp/gigrig-spare-test.XXXXXX)"
MAIN_MNT="$WORK/main"
LOOK="$WORK/look"
fails=0
loops=()

cleanup() {
    set +e
    for m in "$LOOK/boot/efi" "$LOOK" "$MAIN_MNT/boot/efi" "$MAIN_MNT" /run/gigrig-spare/target/boot/efi /run/gigrig-spare/target; do
        mountpoint -q "$m" 2>/dev/null && umount "$m"
    done
    for l in "${loops[@]}"; do losetup -d "$l" 2>/dev/null; done
    rm -rf "$WORK"
}
trap cleanup EXIT

ok()   { printf 'PASS  %s\n' "$1"; }
bad()  { printf 'FAIL  %s\n' "$1"; fails=$((fails + 1)); }
check() { if eval "$2"; then ok "$1"; else bad "$1"; fi; }

run() { GIGRIG_SPARE_TEST_SOURCE="$MAIN_MNT" "$SCRIPT" "$@"; }
# Runs it expecting a refusal, and keeps what it said in $said.
refused() { said="$(GIGRIG_SPARE_TEST_SOURCE="${SRC_FOR:-$MAIN_MNT}" "$SCRIPT" "$@" 2>&1)" && return 1; return 0; }

drive() {   # drive <name> <MB>  ->  the loop device
    truncate -s "${2}M" "$WORK/$1"
    local l
    l="$(losetup -fP --show "$WORK/$1")"
    loops+=("$l")
    printf '%s' "$l"
}

# What "status" says holds these words. (Its words are read whole first: a reader that stops early would stop the script.)
status_says() { local all; all="$(GIGRIG_SPARE_TEST_SOURCE="${SRC_FOR:-$MAIN_MNT}" "$SCRIPT" status)"; grep -q "$1" <<< "$all"; }

part() { lsblk -lno NAME,TYPE "$1" | awk -v n="$2" '$2 == "part" {c++; if (c == n) print "/dev/" $1}'; }

# Everything on the main drive, as one number, so "never written to" can be proved.
main_sum() {
    ( cd "$MAIN_MNT" && find . -path ./var/lib/gigrig-spare -prune -o -path ./etc/gigrig-spare -prune -o -type f -print0 | sort -z | xargs -0 sha256sum | sha256sum | cut -d' ' -f1 )
}

look_at() {     # mount a drive's two partitions to look at them
    mkdir -p "$LOOK"
    mount "$(part "$1" 2)" "$LOOK"
    mount "$(part "$1" 1)" "$LOOK/boot/efi"
}
look_away() { umount "$LOOK/boot/efi"; umount "$LOOK"; }

echo "== Making the pretend drives"
MAIN="$(drive main.img 200)"
SPARE="$(drive spare.img 260)"
OTHER="$(drive other.img 200)"

printf 'label: gpt\n,64MiB,U\n,,L\n' | sfdisk --quiet "$MAIN"
partprobe "$MAIN" 2>/dev/null || true; udevadm settle 2>/dev/null || true; sleep 1
mkfs.vfat -F 32 "$(part "$MAIN" 1)" > /dev/null
mkfs.ext4 -q -F "$(part "$MAIN" 2)"
mkdir -p "$MAIN_MNT"
mount "$(part "$MAIN" 2)" "$MAIN_MNT"
mkdir -p "$MAIN_MNT/boot/efi"
mount "$(part "$MAIN" 1)" "$MAIN_MNT/boot/efi"
ROOT_ID="$(blkid -s UUID -o value "$(part "$MAIN" 2)")"
EFI_ID="$(blkid -s UUID -o value "$(part "$MAIN" 1)")"

# A small pretend system: the files the copy has to get right.
mkdir -p "$MAIN_MNT"/{etc,boot/grub,tmp,var/tmp,home/rig/gigrig/builds/build-311,home/rig/.config/GigRig,home/rig/.cache/x} \
         "$MAIN_MNT/home/rig/Documents/GigRig"/{Songs,Recordings/Gig} "$MAIN_MNT/boot/efi/EFI"/{ubuntu,BOOT}
ln -s builds/build-311 "$MAIN_MNT/home/rig/gigrig/current"
echo "the app" > "$MAIN_MNT/home/rig/gigrig/builds/build-311/GigRig"
echo "a song" > "$MAIN_MNT/home/rig/Documents/GigRig/Songs/Dreams.txt"
echo "mixer=1" > "$MAIN_MNT/home/rig/.config/GigRig/mixer.txt"
head -c 3000000 /dev/urandom > "$MAIN_MNT/home/rig/Documents/GigRig/Recordings/Gig/main.wav"
echo "scratch" > "$MAIN_MNT/tmp/scratch"; echo "cache" > "$MAIN_MNT/home/rig/.cache/x/y"
printf '/dev/disk/by-uuid/%s / ext4 defaults 0 1\n/dev/disk/by-uuid/%s /boot/efi vfat defaults 0 1\n/swap.img none swap sw 0 0\n' "$ROOT_ID" "$EFI_ID" > "$MAIN_MNT/etc/fstab"
printf 'search --no-floppy --fs-uuid --set=root %s\nlinux /boot/vmlinuz root=UUID=%s ro preempt=full threadirqs\n' "$ROOT_ID" "$ROOT_ID" > "$MAIN_MNT/boot/grub/grub.cfg"
printf "search.fs_uuid %s root\nset prefix=(\$root)'/boot/grub'\n" "$ROOT_ID" > "$MAIN_MNT/boot/efi/EFI/ubuntu/grub.cfg"
for f in shimx64.efi grubx64.efi mmx64.efi; do echo "$f" > "$MAIN_MNT/boot/efi/EFI/ubuntu/$f"; done
echo "old" > "$MAIN_MNT/boot/efi/EFI/BOOT/BOOTX64.EFI"; echo "fallback" > "$MAIN_MNT/boot/efi/EFI/BOOT/fbx64.efi"
head -c 1000000 /dev/zero > "$MAIN_MNT/swap.img"
sync

echo "== Before set-up"
check "status says it is not set up" 'status_says "Not set up"'
check "a copy is refused before set-up" 'refused copy && grep -q "not set up" <<< "$said"'

echo "== Set-up"
check "the drive the system is on can not be chosen as the spare" 'refused setup --yes --serial main.img'
before="$(main_sum)"
run setup --yes --serial spare.img
check "set-up wrote its file" 'grep -q "^spare serial = spare.img$" "$MAIN_MNT/etc/gigrig-spare/spare-drive.conf" && grep -q "^main serial = main.img$" "$MAIN_MNT/etc/gigrig-spare/spare-drive.conf"'
check "the spare has its two partitions" '[ "$(lsblk -lno TYPE "$SPARE" | grep -c part)" -eq 2 ]'
check "the other drive was not touched" '[ "$(lsblk -lno TYPE "$OTHER" | grep -c part)" -eq 0 ]'
check "status says nothing is marked yet" 'status_says "nothing has been marked as good yet"'

echo "== Mark as good"
run mark-good
check "the main drive holds exactly what it held" '[ "$(main_sum)" = "$before" ]'
check "nothing is left mounted" '! mountpoint -q /run/gigrig-spare/target'
check "status says when it was marked and which build" 'status_says "Marked as good: .*holding build-311"'
SPARE_ROOT_ID="$(blkid -s UUID -o value "$(part "$SPARE" 2)")"
SPARE_EFI_ID="$(blkid -s UUID -o value "$(part "$SPARE" 1)")"
look_at "$SPARE"
check "the app, the songs and the settings are on the spare" 'cmp -s "$MAIN_MNT/home/rig/gigrig/builds/build-311/GigRig" "$LOOK/home/rig/gigrig/builds/build-311/GigRig" && cmp -s "$MAIN_MNT/home/rig/Documents/GigRig/Songs/Dreams.txt" "$LOOK/home/rig/Documents/GigRig/Songs/Dreams.txt" && cmp -s "$MAIN_MNT/home/rig/.config/GigRig/mixer.txt" "$LOOK/home/rig/.config/GigRig/mixer.txt"'
check "the link to the build in use came across as a link" '[ "$(readlink "$LOOK/home/rig/gigrig/current")" = "builds/build-311" ]'
check "recordings, scratch files and the swap file's contents are left out" '[ ! -e "$LOOK/home/rig/Documents/GigRig/Recordings/Gig/main.wav" ] && [ ! -e "$LOOK/tmp/scratch" ] && [ ! -e "$LOOK/home/rig/.cache/x/y" ]'
check "the spare's list of drives names the spare, not the main drive" 'grep -q "$SPARE_ROOT_ID" "$LOOK/etc/fstab" && grep -q "$SPARE_EFI_ID" "$LOOK/etc/fstab" && ! grep -q "$ROOT_ID" "$LOOK/etc/fstab" && ! grep -q "$EFI_ID" "$LOOK/etc/fstab"'
check "the spare starts its own system, with the realtime options" '[ "$(grep -c "$SPARE_ROOT_ID" "$LOOK/boot/grub/grub.cfg")" -eq 2 ] && ! grep -q "$ROOT_ID" "$LOOK/boot/grub/grub.cfg" && grep -q "preempt=full threadirqs" "$LOOK/boot/grub/grub.cfg"'
check "the spare's start-up partition points at the spare" 'grep -q "$SPARE_ROOT_ID" "$LOOK/boot/efi/EFI/ubuntu/grub.cfg" && grep -q "$SPARE_ROOT_ID" "$LOOK/boot/efi/EFI/BOOT/grub.cfg"'
check "the spare can be started from the start-up menu" 'grep -q shimx64 "$LOOK/boot/efi/EFI/BOOT/BOOTX64.EFI" && [ -f "$LOOK/boot/efi/EFI/BOOT/grubx64.efi" ]'
check "the spare never adds itself to the computer's start-up list" '[ ! -e "$LOOK/boot/efi/EFI/BOOT/fbx64.efi" ]'
check "the spare says it is the spare, and that its copy finished" '[ -f "$LOOK/etc/gigrig-spare/This is the spare drive.txt" ] && [ ! -e "$LOOK/etc/gigrig-spare/Not finished.txt" ] && grep -q "^build: build-311" "$LOOK/var/lib/gigrig-spare/Last good.txt"'
check "the main drive does not say it is the spare" '[ ! -e "$MAIN_MNT/etc/gigrig-spare/This is the spare drive.txt" ]'
look_away

echo "== A second copy follows what changed"
echo "a newer song" > "$MAIN_MNT/home/rig/Documents/GigRig/Songs/New.txt"
rm "$MAIN_MNT/home/rig/Documents/GigRig/Songs/Dreams.txt"
mkdir -p "$MAIN_MNT/home/rig/gigrig/builds/build-313"; echo "newer app" > "$MAIN_MNT/home/rig/gigrig/builds/build-313/GigRig"
ln -sfn builds/build-313 "$MAIN_MNT/home/rig/gigrig/current"
run mark-good > /dev/null
look_at "$SPARE"
check "new files arrive and deleted ones go" '[ -f "$LOOK/home/rig/Documents/GigRig/Songs/New.txt" ] && [ ! -e "$LOOK/home/rig/Documents/GigRig/Songs/Dreams.txt" ]'
check "the spare still names itself after the second copy" 'grep -q "$SPARE_ROOT_ID" "$LOOK/etc/fstab" && ! grep -q "$ROOT_ID" "$LOOK/boot/grub/grub.cfg" && grep -q "^build: build-313" "$LOOK/etc/gigrig-spare/This is the spare drive.txt"'
look_away

echo "== Refusals"
CONF="$MAIN_MNT/etc/gigrig-spare/spare-drive.conf"
cp "$CONF" "$WORK/conf.keep"
before="$(main_sum)"

mkdir -p "$LOOK"; mount "$(part "$SPARE" 2)" "$LOOK"
check "a spare with something in use on it is not copied onto" 'refused copy && grep -q "in use" <<< "$said"'
umount "$LOOK"

sed -i 's/^spare serial = .*/spare serial = main.img/' "$CONF"
check "a set-up file naming the main drive as the spare is refused" 'refused copy'
cp "$WORK/conf.keep" "$CONF"

sed -i 's/^spare serial = .*/spare serial = gone.img/' "$CONF"
check "a spare that is not in the computer is refused" 'refused copy && grep -q "not in the computer" <<< "$said"'
cp "$WORK/conf.keep" "$CONF"

sed -i 's/^spare serial = .*/spare serial = other.img/' "$CONF"
check "another drive given the spare's name is not written to" 'refused copy && grep -q "not on" <<< "$said" && [ "$(lsblk -lno TYPE "$OTHER" | grep -c part)" -eq 0 ]'
cp "$WORK/conf.keep" "$CONF"

sed -i 's/^main serial = .*/main serial = other.img/' "$CONF"
check "started from a drive the set-up does not expect: refused" 'refused copy && grep -q "did not start from" <<< "$said"'
cp "$WORK/conf.keep" "$CONF"

check "no refusal wrote to the main drive or left a copy looking unfinished" '[ "$(main_sum)" = "$before" ] && [ ! -e "$MAIN_MNT/var/lib/gigrig-spare/Not finished.txt" ] && status_says "Marked as good"'

echo "== A copy that fails part way"
mkdir -p "$WORK/bin"
printf '#!/bin/sh\nexit 12\n' > "$WORK/bin/rsync"; chmod +x "$WORK/bin/rsync"
check "a failed copy stops with a problem" '! PATH="$WORK/bin:$PATH" GIGRIG_SPARE_TEST_SOURCE="$MAIN_MNT" "$SCRIPT" copy > /dev/null 2>&1'
check "status says the spare can not be relied on" 'status_says "did not finish"'
check "nothing is left mounted after the failure" '! mountpoint -q /run/gigrig-spare/target'
look_at "$SPARE"
check "the spare itself says its copy never finished" '[ -f "$LOOK/etc/gigrig-spare/Not finished.txt" ] && [ ! -e "$LOOK/etc/gigrig-spare/This is the spare drive.txt" ]'
look_away
SRC_FOR="$MAIN_MNT"
run mark-good > /dev/null
check "a copy that finishes clears the problem" 'status_says "Marked as good" && [ ! -e "$MAIN_MNT/var/lib/gigrig-spare/Not finished.txt" ]'

echo "== Started from the spare"
umount "$MAIN_MNT/boot/efi"; umount "$MAIN_MNT"
SPARE_MNT="$WORK/spare"
mkdir -p "$SPARE_MNT"
mount "$(part "$SPARE" 2)" "$SPARE_MNT"; mount "$(part "$SPARE" 1)" "$SPARE_MNT/boot/efi"
onspare() { GIGRIG_SPARE_TEST_SOURCE="$SPARE_MNT" "$SCRIPT" "$@"; }
SRC_FOR="$SPARE_MNT"
check "status says the computer is running from the spare" 'SRC_FOR="$SPARE_MNT" status_says "RUNNING FROM THE SPARE DRIVE"'
check "Mark as good is refused there" 'refused copy && grep -q "running from the spare" <<< "$said"'
check "set-up is refused there" 'refused setup --yes --serial main.img'
echo "made while on the spare" > "$SPARE_MNT/home/rig/Documents/GigRig/Songs/On spare.txt"
onspare copy-back --yes > /dev/null
umount "$SPARE_MNT/boot/efi"; umount "$SPARE_MNT"
look_at "$MAIN"
check "copy-back puts the spare's system on the main drive" '[ -f "$LOOK/home/rig/Documents/GigRig/Songs/On spare.txt" ] && [ "$(readlink "$LOOK/home/rig/gigrig/current")" = "builds/build-313" ]'
check "the main drive names itself again" 'grep -q "$ROOT_ID" "$LOOK/etc/fstab" && grep -q "$EFI_ID" "$LOOK/etc/fstab" && ! grep -q "$SPARE_ROOT_ID" "$LOOK/etc/fstab" && [ "$(grep -c "$ROOT_ID" "$LOOK/boot/grub/grub.cfg")" -eq 2 ] && grep -q "$ROOT_ID" "$LOOK/boot/efi/EFI/ubuntu/grub.cfg"'
check "the main drive does not say it is the spare" '[ ! -e "$LOOK/etc/gigrig-spare/This is the spare drive.txt" ] && [ ! -e "$LOOK/etc/gigrig-spare/Not finished.txt" ]'
check "the main drive's recordings were left alone" '[ -f "$LOOK/home/rig/Documents/GigRig/Recordings/Gig/main.wav" ]'
look_away

echo
if [ "$fails" -eq 0 ]; then echo "Spare drive test: all passed."; else echo "Spare drive test: $fails FAILED."; exit 1; fi
