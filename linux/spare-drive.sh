#!/usr/bin/env bash
# Gig Rig: the spare drive (docs/spare-drive.md).
#
# A second drive inside the rig computer holds a whole copy of the system as it was the last time
# it was marked as good: Ubuntu, the app, its settings, the songs, presets and mixer set-ups.
# Starting the computer from that drive goes back to that day, whatever has happened to the main
# drive since (a bad update, a spoiled setting, or the main drive dying).
#
# It is a copy made when asked, never a live mirror, so a bad change can not reach both drives.
#
#   linux/spare-drive.sh status       what is set up and when the spare was last marked as good (changes nothing)
#   linux/spare-drive.sh setup        choose the spare drive, wipe it and make it ready (asks, twice)
#   linux/spare-drive.sh mark-good    copy the system as it is now to the spare ("Mark as good")
#   linux/spare-drive.sh copy-back    when started from the spare: copy it back over the main drive (asks)
#   linux/spare-drive.sh off          forget the spare drive (nothing on it is touched)
#
# Off until "setup" has been run: before that nothing here runs by itself and the app shows no button.
#
# THE RULES THIS SCRIPT KEEPS (for Claude: do not weaken any of them)
#   1. It never writes to the drive the computer started from. The drive to write to is found by
#      its serial number, written down at set-up, and checked again before every copy.
#   2. It writes only to the two partitions it made at set-up (found by their own ids), and only
#      after seeing them mounted where it expects.
#   3. A drive with anything mounted from it is never wiped and never copied onto.
#   4. A copy that did not finish is said to be unfinished, on both drives, until one does finish.
#   5. The computer's own start-up order (the BIOS's list) is never changed.
#
# The words in the files this writes (the .conf, "Last good.txt", "Copying.txt", "Not finished.txt",
# "This is the spare drive.txt") are read by the app and are on Tom's disk: never rename, only add.

set -euo pipefail

# The self-test in CI copies a small pretend system instead of the real one. sudo drops this
# variable unless the caller is already allowed to run anything as root.
SRC="${GIGRIG_SPARE_TEST_SOURCE:-/}"
SRC="${SRC%/}"
TESTING=0
EFI_SIZE="1GiB"                     # the spare's start-up partition
SPACE_KB=$(( 2 * 1024 * 1024 ))     # room the spare must have beyond what is copied
if [ -n "$SRC" ]; then TESTING=1; EFI_SIZE="64MiB"; SPACE_KB=0; fi

CONF_DIR="$SRC/etc/gigrig-spare"
CONF="$CONF_DIR/spare-drive.conf"
STATE_DIR="$SRC/var/lib/gigrig-spare"
HELPER="/usr/local/sbin/gigrig-spare-drive"
SUDOERS="/etc/sudoers.d/gigrig-spare-drive"
MNT="/run/gigrig-spare/target"
LOCK="/run/gigrig-spare/lock"
MARKER="This is the spare drive.txt"
UNFINISHED="Not finished.txt"

SELF="$(readlink -f "${BASH_SOURCE[0]}")"

say()  { printf '%s\n' "$*"; }
stop() { printf 'STOPPED: %s\n' "$*" >&2; exit 1; }

# ---- reading the set-up file -----------------------------------------------
conf() {    # conf "spare serial"  ->  its value, or nothing
    [ -f "$CONF" ] || return 0
    sed -n "s/^$1 *= *//p" "$CONF" | head -1
}

# ---- finding drives ----------------------------------------------------------
# A drive's serial number. In the CI test the drives are files, which have none, so the file's name stands in.
serial_of() {   # serial_of /dev/nvme1n1
    local s
    s="$(lsblk -dno SERIAL "$1" 2>/dev/null | tr -d '[:space:]' || true)"
    if [ -z "$s" ] && [ "$TESTING" -eq 1 ]; then
        s="$(losetup -nO BACK-FILE "$1" 2>/dev/null | xargs -r basename 2>/dev/null || true)"
    fi
    printf '%s' "$s"
}

# The whole drive a partition is on: /dev/nvme0n1p2 -> /dev/nvme0n1
drive_of() {
    local top
    top="$(lsblk -slno NAME,TYPE "$1" 2>/dev/null | awk '$2 == "disk" || $2 == "loop" {print $1}' | head -1 || true)"
    if [ -n "$top" ]; then printf '/dev/%s' "$top"; else printf '%s' "$1"; fi
}

# Every drive the running system is started from: the one holding / and the one holding /boot/efi.
boot_drives() {
    local where dev
    for where in "$SRC/" "$SRC/boot/efi" "$SRC/boot"; do
        dev="$(findmnt -no SOURCE --target "$where" 2>/dev/null | head -1 || true)"
        case "$dev" in /dev/*) drive_of "$dev"; printf '\n' ;; esac
    done | sort -u
}

# The partition the running system's / (or /boot/efi) is on, and its id.
part_at() { findmnt -no SOURCE --target "$1" 2>/dev/null | head -1; }
uuid_of() { blkid -p -s UUID -o value "$1" 2>/dev/null || true; }

# The drive with this serial number. Nothing if there is none, or more than one.
drive_with_serial() {
    local want="$1" d found=""
    [ -n "$want" ] || return 0
    while read -r d; do
        [ -n "$d" ] || continue
        if [ "$(serial_of "/dev/$d")" = "$want" ]; then
            [ -z "$found" ] || return 0
            found="/dev/$d"
        fi
    done < <(lsblk -dno NAME,TYPE 2>/dev/null | awk '$2 == "disk" || $2 == "loop" {print $1}')
    printf '%s' "$found"
}

# The partition with this id, by asking each partition of one drive (never by a system-wide look-up,
# so a second drive carrying the same id can never be picked by mistake).
part_on_drive() {   # part_on_drive /dev/nvme1n1 <uuid>
    local drive="$1" want="$2" p
    while read -r p; do
        [ -n "$p" ] || continue
        if [ "$(uuid_of "/dev/$p")" = "$want" ]; then printf '/dev/%s' "$p"; return 0; fi
    done < <(lsblk -lno NAME,TYPE "$drive" 2>/dev/null | awk '$2 == "part" {print $1}')
}

mounted_from() {    # anything mounted from this drive, other than our own mount
    lsblk -lno MOUNTPOINT "$1" 2>/dev/null | grep -v "^$MNT" | grep . || true
}

is_boot_drive() {
    local d
    while read -r d; do [ "$d" = "$1" ] && return 0; done < <(boot_drives)
    return 1
}

on_the_spare() { [ -f "$CONF_DIR/$MARKER" ] || [ -f "$CONF_DIR/$UNFINISHED" ]; }

running_build() {
    local user link="" l
    user="$(conf "user")"
    for l in "$SRC/home/${user:-rig}/gigrig/current" "$SRC"/home/*/gigrig/current; do
        [ -n "$link" ] || link="$(readlink "$l" 2>/dev/null || true)"
    done
    if [ -n "$link" ]; then basename "$link"; else printf 'unknown'; fi
}

need_root() {
    [ "$(id -u)" -eq 0 ] || stop "This step needs the computer's password. Run it as: sudo $0 $*"
}

# ---- status (changes nothing) ---------------------------------------------------
status() {
    say "GIG RIG SPARE DRIVE"
    if [ ! -f "$CONF" ]; then
        say "  Not set up. Nothing is copied anywhere until 'linux/spare-drive.sh setup' has been run."
        return 0
    fi

    local serial drive
    serial="$(conf "spare serial")"
    drive="$(drive_with_serial "$serial")"
    say "  Spare drive: $(conf "spare model") (serial $serial), set up $(conf "set up")"
    if [ -z "$drive" ]; then say "  PROBLEM: that drive is not in the computer now."
    else say "  It is in the computer as $drive."; fi

    if [ -f "$CONF_DIR/$UNFINISHED" ]; then
        say "  PROBLEM: the computer is running from the spare drive, and the copy on it never finished."
    elif [ -f "$CONF_DIR/$MARKER" ]; then
        say "  RUNNING FROM THE SPARE DRIVE now ($(sed -n 's/^marked: *//p' "$CONF_DIR/$MARKER"), $(sed -n 's/^build: *//p' "$CONF_DIR/$MARKER"))."
        say "  The main drive is as it was left. To put this copy back over it: linux/spare-drive.sh copy-back"
    elif [ -f "$STATE_DIR/Copying.txt" ] && [ -d "/proc/$(sed -n 's/^pid: *//p' "$STATE_DIR/Copying.txt")" ] \
         && [ "$(sed -n 's/^start: *//p' "$STATE_DIR/Copying.txt")" = "$(cat /proc/sys/kernel/random/boot_id 2>/dev/null)" ]; then
        say "  Copying now: $(sed -n 's/^step: *//p' "$STATE_DIR/Copying.txt")"
    elif [ -f "$STATE_DIR/Copying.txt" ] || [ -f "$STATE_DIR/$UNFINISHED" ]; then
        say "  PROBLEM: the last copy did not finish, so the spare can not be relied on. Mark as good again."
        [ -f "$STATE_DIR/$UNFINISHED" ] && say "  Why: $(sed -n 's/^why: *//p' "$STATE_DIR/$UNFINISHED")"
    elif [ -f "$STATE_DIR/Last good.txt" ]; then
        say "  Marked as good: $(sed -n 's/^marked: *//p' "$STATE_DIR/Last good.txt"), holding $(sed -n 's/^build: *//p' "$STATE_DIR/Last good.txt") (the copy took $(sed -n 's/^took: *//p' "$STATE_DIR/Last good.txt"))."
        say "  Running now: $(running_build)."
    else
        say "  Ready, and nothing has been marked as good yet."
    fi

    if [ -f "$HELPER" ] && ! cmp -s "$SELF" "$HELPER"; then
        say "  NOTE: the app's copy of this script is an older one. To bring it up to date: sudo linux/spare-drive.sh refresh"
    fi
}

# ---- setup -------------------------------------------------------------------------
install_helper() {
    [ "$TESTING" -eq 0 ] || return 0
    local user="$1"
    [ "$SELF" = "$HELPER" ] || install -o root -g root -m 0755 "$SELF" "$HELPER"
    # The app may run exactly one thing as root with no password: this script's copy, with the one word "copy".
    local tmp
    tmp="$(mktemp)"
    printf '%s ALL=(root) NOPASSWD: %s copy\n' "$user" "$HELPER" > "$tmp"
    if visudo -cf "$tmp" > /dev/null 2>&1; then
        install -o root -g root -m 0440 "$tmp" "$SUDOERS"
    else
        rm -f "$tmp"
        stop "Could not write the rule that lets the app start a copy. Nothing else was changed after the drive was made ready."
    fi
    rm -f "$tmp"
}

setup() {
    local want_serial="" yes=0
    while [ $# -gt 0 ]; do
        case "$1" in
            --serial) want_serial="${2:-}"; shift ;;
            --yes)    yes=1 ;;
            *)        stop "Unknown option: $1" ;;
        esac
        shift
    done
    need_root setup

    on_the_spare && stop "The computer is running from the spare drive. Set-up is done from the main drive."
    for tool in rsync sfdisk mkfs.vfat mkfs.ext4 lsblk findmnt blkid flock; do
        command -v "$tool" > /dev/null 2>&1 || stop "The program '$tool' is missing. Run: sudo apt-get install -y rsync dosfstools e2fsprogs util-linux"
    done

    local boots
    boots="$(boot_drives)"
    [ -n "$boots" ] || stop "Could not work out which drive the computer started from, so no drive is safe to wipe."
    [ -n "$(part_at "$SRC/boot/efi")" ] && [ "$(part_at "$SRC/boot/efi")" != "$(part_at "$SRC/")" ] \
        || stop "This computer has no separate start-up (EFI) partition, so a copy could not be made able to start it. Nothing was changed."

    say "The computer started from: $(printf '%s' "$boots" | xargs)   <- never touched"
    say
    say "Drives that could be the spare:"
    local -a choices=()
    local d dev tran rm
    while read -r d; do
        [ -n "$d" ] || continue
        dev="/dev/$d"
        is_boot_drive "$dev" && continue
        tran="$(lsblk -dno TRAN "$dev" 2>/dev/null | tr -d '[:space:]' || true)"
        rm="$(lsblk -dno RM "$dev" 2>/dev/null | tr -d '[:space:]' || true)"
        if [ "$TESTING" -eq 0 ]; then
            [ "$tran" = "usb" ] && continue         # a USB stick or drive: backups go there, not this
            [ "$rm" = "1" ] && continue
        fi
        [ -n "$(serial_of "$dev")" ] || continue
        [ -z "$(mounted_from "$dev")" ] || { say "  (skipped $dev: something on it is in use)"; continue; }
        choices+=("$dev")
        say "  $dev   $(lsblk -dno SIZE,MODEL "$dev" | xargs)   serial $(serial_of "$dev")"
        lsblk -no NAME,SIZE,FSTYPE,LABEL "$dev" | tail -n +2 | sed 's/^/        on it now: /'
    done < <(lsblk -dno NAME,TYPE | awk -v t="$TESTING" '$2 == "disk" || (t == 1 && $2 == "loop") {print $1}')

    [ "${#choices[@]}" -gt 0 ] || stop "No second drive found inside the computer. Fit the spare drive in the second slot, start the computer and run this again."

    local target=""
    if [ -n "$want_serial" ]; then
        for dev in "${choices[@]}"; do [ "$(serial_of "$dev")" = "$want_serial" ] && target="$dev"; done
        [ -n "$target" ] || stop "No drive with the serial number $want_serial can be used as the spare."
    elif [ "${#choices[@]}" -eq 1 ]; then
        target="${choices[0]}"
    else
        say
        read -r -p "Type the serial number of the drive to use as the spare: " want_serial
        for dev in "${choices[@]}"; do [ "$(serial_of "$dev")" = "$want_serial" ] && target="$dev"; done
        [ -n "$target" ] || stop "That is not the serial number of one of the drives listed. Nothing was changed."
    fi

    local serial model
    serial="$(serial_of "$target")"
    model="$(lsblk -dno MODEL "$target" | xargs || true)"

    # Big enough for what is on the main drive now, with room to grow?
    local used_kb size_kb
    used_kb="$(needed_kb)"
    size_kb="$(( $(lsblk -dbno SIZE "$target") / 1024 ))"
    [ "$size_kb" -gt $(( used_kb * 12 / 10 + SPACE_KB )) ] \
        || stop "$target is too small: it holds $(( size_kb / 1024 / 1024 )) GB and the system needs about $(( used_kb * 12 / 10 / 1024 / 1024 + 2 )) GB."

    say
    say "EVERYTHING on $target ($model, serial $serial) will be WIPED."
    if [ "$yes" -eq 0 ]; then
        local last4="${serial: -4}" answer
        read -r -p "To go on, type the last four characters of its serial number ($last4): " answer
        [ "$answer" = "$last4" ] || stop "That did not match. Nothing was changed."
        read -r -p "Type WIPE (capitals) to wipe it and make it the spare: " answer
        [ "$answer" = "WIPE" ] || stop "Nothing was changed."
    fi

    # Look again, right before writing: still not a drive we started from, still nothing in use on it.
    is_boot_drive "$target" && stop "$target is a drive the computer started from. Nothing was changed."
    [ "$(serial_of "$target")" = "$serial" ] || stop "$target changed while waiting. Nothing was changed."
    [ -z "$(mounted_from "$target")" ] || stop "Something on $target is in use. Nothing was changed."

    say "== Making the spare ready"
    wipefs -aq "$target" 2>/dev/null || true
    printf 'label: gpt\n,%s,U\n,,L\n' "$EFI_SIZE" | sfdisk --quiet --wipe always --wipe-partitions always "$target"
    command -v partprobe > /dev/null 2>&1 && partprobe "$target" 2>/dev/null || true
    command -v udevadm > /dev/null 2>&1 && udevadm settle 2>/dev/null || true
    sleep 1

    local -a parts=()
    mapfile -t parts < <(lsblk -lno NAME,TYPE "$target" | awk '$2 == "part" {print "/dev/" $1}')
    [ "${#parts[@]}" -eq 2 ] || stop "The new partitions on $target did not appear. Restart the computer and run setup again."
    mkfs.vfat -F 32 -n RIGSPARE "${parts[0]}" > /dev/null
    mkfs.ext4 -q -F -L gigrig-spare "${parts[1]}"
    command -v udevadm > /dev/null 2>&1 && udevadm settle 2>/dev/null || true

    local main_root main_efi main_drive
    main_root="$(part_at "$SRC/")"
    main_efi="$(part_at "$SRC/boot/efi")"
    main_drive="$(drive_of "$main_root")"

    mkdir -p "$CONF_DIR" "$STATE_DIR"
    chmod 755 "$CONF_DIR" "$STATE_DIR"
    rm -f "$STATE_DIR/Last good.txt" "$STATE_DIR/Copying.txt" "$STATE_DIR/$UNFINISHED"
    {
        printf 'spare serial = %s\n' "$serial"
        printf 'spare model = %s\n' "$model"
        printf 'spare root = %s\n' "$(uuid_of "${parts[1]}")"
        printf 'spare efi = %s\n' "$(uuid_of "${parts[0]}")"
        printf 'main serial = %s\n' "$(serial_of "$main_drive")"
        printf 'main root = %s\n' "$(uuid_of "$main_root")"
        printf 'main efi = %s\n' "$(uuid_of "$main_efi")"
        printf 'user = %s\n' "${SUDO_USER:-rig}"
        printf 'set up = %s\n' "$(date '+%F %H:%M')"
    } > "$CONF.new"
    mv "$CONF.new" "$CONF"
    chmod 644 "$CONF"

    [ -n "$(conf "spare root")" ] && [ -n "$(conf "main root")" ] && [ -n "$(conf "main serial")" ] \
        || { rm -f "$CONF"; stop "Could not read the drives' ids after making the spare ready. Run setup again."; }

    install_helper "${SUDO_USER:-rig}"

    say
    say "The spare drive is ready. Nothing is on it yet."
    say "When the rig is as you want it: the app's Rig screen, Spare drive, Mark as good (or linux/spare-drive.sh mark-good)."
}

refresh() {
    need_root refresh
    [ -f "$CONF" ] || stop "The spare drive is not set up."
    install_helper "$(conf "user")"
    say "The app's copy of this script is up to date."
}

turn_off() {
    need_root off
    rm -f "$CONF" "$SUDOERS" "$HELPER"
    say "The spare drive is forgotten: nothing will be copied to it. What is on it has not been touched."
}

# ---- the copy ------------------------------------------------------------------------
# What the running system holds that would be copied, in KB (recordings are left out: they are big,
# and they are kept by copying them to USB from the Recordings page).
needed_kb() {
    local used rec=0 r
    used="$(df -Pk "$SRC/" | awk 'NR == 2 {print $3}')"
    for r in "$SRC"/home/*/Documents/GigRig/Recordings; do
        [ -d "$r" ] && rec=$(( rec + $(du -skx "$r" 2>/dev/null | awk '{print $1}') ))
    done
    printf '%s' $(( used > rec ? used - rec : used ))
}

step() {    # say where the copy is up to, for the app's Rig screen and for "status"
    say "== $1"
    {
        printf 'pid: %s\n' "$$"
        printf 'start: %s\n' "$(cat /proc/sys/kernel/random/boot_id 2>/dev/null)"
        printf 'began: %s\n' "$BEGAN_WORDS"
        printf 'step: %s\n' "$1"
    } > "$STATE_DIR/Copying.txt.new"
    mv "$STATE_DIR/Copying.txt.new" "$STATE_DIR/Copying.txt"
}

unmount_ours() {
    mountpoint -q "$MNT/boot/efi" 2>/dev/null && umount "$MNT/boot/efi" 2>/dev/null || true
    mountpoint -q "$MNT" 2>/dev/null && umount "$MNT" 2>/dev/null || true
}

WHY="it was stopped part way"
copy_failed() {
    local code=$?
    trap - EXIT
    if [ "$COPY_BEGUN" -eq 1 ]; then
        mkdir -p "$STATE_DIR"
        printf 'when: %s\nwhy: %s\n' "$(date '+%F %H:%M')" "$WHY" > "$STATE_DIR/$UNFINISHED"
        rm -f "$STATE_DIR/Copying.txt"
    fi
    unmount_ours
    [ "$code" -ne 0 ] || code=1
    printf 'STOPPED: the copy did not finish (%s). The spare can not be relied on until a copy finishes.\n' "$WHY" >&2
    exit "$code"
}

# Swap one drive's ids for the other's in a file that names them.
swap_ids() {    # swap_ids <file> <from root> <to root> <from efi> <to efi>
    local f="$1"
    [ -f "$f" ] || return 0
    sed -i "s/$2/$3/g" "$f"
    [ -n "$4" ] && [ -n "$5" ] && sed -i "s/$4/$5/g" "$f"
    return 0
}

# copy to-spare | to-main
copy() {
    local way="$1"
    need_root "$way"
    [ -f "$CONF" ] || stop "The spare drive is not set up (linux/spare-drive.sh setup)."
    for tool in rsync lsblk findmnt blkid flock; do
        command -v "$tool" > /dev/null 2>&1 || stop "The program '$tool' is missing."
    done

    local spare_serial main_serial spare_root spare_efi main_root main_efi
    spare_serial="$(conf "spare serial")"; main_serial="$(conf "main serial")"
    spare_root="$(conf "spare root")";     spare_efi="$(conf "spare efi")"
    main_root="$(conf "main root")";       main_efi="$(conf "main efi")"
    [ -n "$spare_serial" ] && [ -n "$main_serial" ] && [ -n "$spare_root" ] && [ -n "$main_root" ] \
        || stop "The set-up file is not complete. Run linux/spare-drive.sh setup again."
    [ "$spare_serial" != "$main_serial" ] || stop "The set-up file names one drive as both main and spare. Run setup again."

    # Which way: where we are running from, and which drive is written to.
    local from_serial to_serial to_root_id to_efi_id from_root_id from_efi_id
    if [ "$way" = "to-spare" ]; then
        on_the_spare && stop "The computer is running from the spare drive, so there is nothing newer to mark as good. (To put this copy back on the main drive: copy-back.)"
        from_serial="$main_serial"; to_serial="$spare_serial"
        from_root_id="$main_root";  from_efi_id="$main_efi"
        to_root_id="$spare_root";   to_efi_id="$spare_efi"
    else
        [ -f "$CONF_DIR/$MARKER" ] || stop "Copying back is only done when the computer has been started from a finished spare copy."
        from_serial="$spare_serial"; to_serial="$main_serial"
        from_root_id="$spare_root";  from_efi_id="$spare_efi"
        to_root_id="$main_root";     to_efi_id="$main_efi"
    fi

    # Rule 1: the drive we started from is the one the set-up file says we should be on, and it is not the target.
    local here here_root target
    here_root="$(part_at "$SRC/")"
    here="$(drive_of "$here_root")"
    [ "$(serial_of "$here")" = "$from_serial" ] || stop "The computer did not start from the drive the set-up expects (serial $from_serial). Nothing was copied."
    [ "$(uuid_of "$here_root")" = "$from_root_id" ] || stop "The system is not on the partition the set-up expects. Nothing was copied. Run setup again."
    target="$(drive_with_serial "$to_serial")"
    [ -n "$target" ] || stop "The drive to copy to (serial $to_serial) is not in the computer. Nothing was copied."
    is_boot_drive "$target" && stop "The drive to copy to is one the computer started from. Nothing was copied."
    [ "$target" != "$here" ] || stop "The drive to copy to is the one in use. Nothing was copied."

    mkdir -p /run/gigrig-spare "$STATE_DIR"
    exec 9> "$LOCK"
    flock -n 9 || stop "A copy is already running."
    unmount_ours        # one left over from a copy that was cut short

    # Rules 2 and 3: the partitions made at set-up are on that drive, and nothing on it is in use.
    local to_root to_efi=""
    to_root="$(part_on_drive "$target" "$to_root_id")"
    [ -n "$to_root" ] || stop "The partition made at set-up is not on $target any more. Nothing was copied. Run setup again."
    [ -n "$to_efi_id" ] && [ -n "$from_efi_id" ] || stop "The set-up file is not complete. Run linux/spare-drive.sh setup again."
    to_efi="$(part_on_drive "$target" "$to_efi_id")"
    [ -n "$to_efi" ] || stop "The start-up partition made at set-up is not on $target any more. Nothing was copied. Run setup again."
    [ -z "$(mounted_from "$target")" ] || stop "Something on $target is in use. Nothing was copied."

    local need room
    need="$(needed_kb)"
    room="$(( $(lsblk -bno SIZE "$to_root" | head -1) / 1024 ))"
    [ "$room" -gt $(( need * 11 / 10 + SPACE_KB / 2 )) ] \
        || stop "Not enough room: the system needs about $(( need / 1024 / 1024 + 1 )) GB and the drive to copy to holds $(( room / 1024 / 1024 )) GB."

    # From here the target is being changed, so a stop leaves "Not finished" behind.
    BEGAN="$(date +%s)"; BEGAN_WORDS="$(date '+%F %H:%M')"
    COPY_BEGUN=1
    trap copy_failed EXIT
    trap 'WHY="it was stopped by hand or by the computer shutting down"; exit 1' INT TERM HUP

    rm -f "$STATE_DIR/$UNFINISHED"
    step "1 of 4: getting the drive ready"
    mkdir -p "$MNT"
    WHY="the drive could not be opened"
    mount "$to_root" "$MNT"
    mountpoint -q "$MNT" || exit 1
    [ "$(findmnt -no SOURCE "$MNT")" = "$to_root" ] || exit 1
    mkdir -p "$MNT/etc/gigrig-spare"
    rm -f "$MNT/etc/gigrig-spare/$MARKER"
    printf 'when: %s\nwhy: the copy onto this drive never finished\n' "$BEGAN_WORDS" > "$MNT/etc/gigrig-spare/$UNFINISHED"

    step "2 of 4: copying the system (the longest part)"
    WHY="the copying program reported a problem"
    local polite=()
    command -v ionice > /dev/null 2>&1 && polite=(ionice -c 3)
    local rc=0
    nice -n 19 "${polite[@]}" rsync -aHAXx --numeric-ids --delete \
        --exclude="/etc/gigrig-spare/$MARKER" --exclude="/etc/gigrig-spare/$UNFINISHED" \
        --exclude="/var/lib/gigrig-spare/Copying.txt*" --exclude="/var/lib/gigrig-spare/$UNFINISHED" \
        --exclude='/swap.img' --exclude='/swapfile' --exclude='/lost+found' \
        --exclude='/tmp/*' --exclude='/var/tmp/*' --exclude='/var/cache/apt/archives/*.deb' \
        --exclude='/home/*/.cache/*' --exclude='/home/*/Documents/GigRig/Recordings/*' \
        "$SRC/" "$MNT/" || rc=$?
    # 24: a file vanished while it was being copied, which a running system always has a few of.
    [ "$rc" -eq 0 ] || [ "$rc" -eq 24 ] || exit "$rc"

    step "3 of 4: making it able to start the computer"
    WHY="the copy could not be made able to start the computer"
    swap_ids "$MNT/etc/fstab" "$from_root_id" "$to_root_id" "$from_efi_id" "$to_efi_id"
    swap_ids "$MNT/boot/grub/grub.cfg" "$from_root_id" "$to_root_id" "$from_efi_id" "$to_efi_id"
    if [ -f "$MNT/boot/grub/grub.cfg" ] && grep -q "$from_root_id" "$MNT/boot/grub/grub.cfg"; then exit 1; fi
    if [ -f "$MNT/etc/fstab" ] && grep -q "$from_root_id" "$MNT/etc/fstab"; then exit 1; fi

    # The swap file is not copied (it is only scratch space): make an empty one the same size.
    local sw
    for sw in swap.img swapfile; do
        if [ -f "$SRC/$sw" ] && [ ! -f "$MNT/$sw" ]; then
            fallocate -l "$(stat -c %s "$SRC/$sw")" "$MNT/$sw" 2>/dev/null && chmod 600 "$MNT/$sw" && mkswap -q "$MNT/$sw" > /dev/null 2>&1 || rm -f "$MNT/$sw"
        fi
    done

    if [ -n "$to_efi" ]; then
        mkdir -p "$MNT/boot/efi"
        mount "$to_efi" "$MNT/boot/efi"
        mountpoint -q "$MNT/boot/efi" || exit 1
        [ "$(findmnt -no SOURCE "$MNT/boot/efi")" = "$to_efi" ] || exit 1
        rc=0
        rsync -rt --delete --modify-window=2 "$SRC/boot/efi/" "$MNT/boot/efi/" || rc=$?
        [ "$rc" -eq 0 ] || [ "$rc" -eq 24 ] || exit "$rc"
        local esp="$MNT/boot/efi/EFI" f
        for f in "$esp"/*/grub.cfg; do swap_ids "$f" "$from_root_id" "$to_root_id" "" ""; done
        if [ "$way" = "to-spare" ] && [ -d "$esp/ubuntu" ]; then
            # So the computer can start from this drive when it is picked from the start-up menu, without
            # this drive ever adding itself to the computer's own start-up list (rule 5): the standard
            # start-up file name, and no "fallback" program beside it.
            mkdir -p "$esp/BOOT"
            if [ -f "$esp/ubuntu/shimx64.efi" ]; then cp -f "$esp/ubuntu/shimx64.efi" "$esp/BOOT/BOOTX64.EFI"
            elif [ -f "$esp/ubuntu/grubx64.efi" ]; then cp -f "$esp/ubuntu/grubx64.efi" "$esp/BOOT/BOOTX64.EFI"; fi
            for f in grubx64.efi mmx64.efi grub.cfg; do
                [ -f "$esp/ubuntu/$f" ] && cp -f "$esp/ubuntu/$f" "$esp/BOOT/$f"
            done
            rm -f "$esp/BOOT/fbx64.efi"
            [ -f "$esp/BOOT/BOOTX64.EFI" ] || exit 1
        fi
        for f in "$esp"/*/grub.cfg; do
            if [ -f "$f" ] && grep -q "$from_root_id" "$f"; then exit 1; fi
        done
    fi

    step "4 of 4: finishing"
    WHY="the last part could not be written"
    local took build now
    took="$(( $(date +%s) - BEGAN ))"
    build="$(running_build)"
    now="$(date '+%F %H:%M')"
    rm -f "$MNT/etc/gigrig-spare/$UNFINISHED" "$MNT/var/lib/gigrig-spare/Copying.txt" "$MNT/var/lib/gigrig-spare/$UNFINISHED"
    if [ "$way" = "to-spare" ]; then
        mkdir -p "$MNT/var/lib/gigrig-spare"
        printf 'marked: %s\nmarked-at: %s\nbuild: %s\ntook: %s s\n' "$now" "$(date +%s)" "$build" "$took" > "$STATE_DIR/Last good.txt.new"
        cp -f "$STATE_DIR/Last good.txt.new" "$MNT/var/lib/gigrig-spare/Last good.txt"
        printf 'marked: %s\nmarked-at: %s\nbuild: %s\n' "$now" "$(date +%s)" "$build" > "$MNT/etc/gigrig-spare/$MARKER"
    else
        rm -f "$MNT/etc/gigrig-spare/$MARKER"
    fi
    sync
    [ -n "$to_efi" ] && umount "$MNT/boot/efi"
    umount "$MNT"
    [ "$way" = "to-spare" ] && mv "$STATE_DIR/Last good.txt.new" "$STATE_DIR/Last good.txt"
    rm -f "$STATE_DIR/Copying.txt"
    COPY_BEGUN=0
    trap - EXIT

    say
    if [ "$way" = "to-spare" ]; then
        say "Marked as good: the spare drive now holds the system as it is ($build). It took $took seconds."
    else
        say "The main drive now holds what the spare held ($build). Restart the computer; it starts from the main drive as usual."
    fi
}

COPY_BEGUN=0
BEGAN=0
BEGAN_WORDS=""

case "${1:-status}" in
    status)     status ;;
    setup)      shift; setup "$@" ;;
    refresh)    refresh ;;
    off)        turn_off ;;
    copy)       copy to-spare ;;            # what the app runs, through sudo, with no other word allowed
    mark-good)
        if [ "$(id -u)" -eq 0 ]; then copy to-spare
        elif [ -x "$HELPER" ] && [ "$TESTING" -eq 0 ]; then exec sudo "$HELPER" copy
        else exec sudo "$SELF" copy; fi ;;
    copy-back)
        need_root copy-back
        if [ "${2:-}" != "--yes" ]; then
            say "This copies the spare drive's system over the MAIN drive. What is on the main drive now is lost,"
            say "apart from its recordings. Do it only when you are sure the main drive's system is the bad one."
            read -r -p "Type COPY BACK (capitals) to go on: " answer
            [ "$answer" = "COPY BACK" ] || stop "Nothing was changed."
        fi
        copy to-main ;;
    -h|--help)  sed -n '2,17p' "$0" ;;
    *)          stop "Unknown word: $1 (try --help)" ;;
esac
