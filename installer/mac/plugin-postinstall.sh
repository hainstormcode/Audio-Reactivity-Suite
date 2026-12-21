#!/bin/sh
# The package builder supplies both constants. The worker is read from
# the package before changing users, so the user needs no package access.
product='@PRODUCT@'
format='@FORMAT@'
worker="$(/usr/bin/dirname "$0")/migrate-legacy.sh"
volume=${3:-/}
/bin/sh "$worker" "$product" "$format" "$volume" || echo "System plug-in migration skipped" >&2

if [ "$volume" = / ]; then
    uid=$(/usr/bin/stat -f %u /dev/console 2>/dev/null)
    case "$uid" in
        ''|*[!0-9]*) ;;
        *)
            if [ "$uid" -ge 501 ]; then
                /usr/bin/sudo -n -H -u "#$uid" -- /bin/sh -s -- "$product" "$format" user < "$worker" ||
                    echo "User plug-in migration skipped" >&2
            fi
            ;;
    esac
    if [ "$format" = au ]; then
        /usr/bin/killall AudioComponentRegistrar >/dev/null 2>&1 || :
    fi
fi
exit 0
