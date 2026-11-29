#!/bin/sh
rgslide-ui /usr/share/rgslide/ui/screen.menu
rc=$?
case "$(uname -r)" in 6.*) [ -x /usr/local/sbin/rgslide-mainline-refresh ] && /usr/local/sbin/rgslide-mainline-refresh es 2>/dev/null || true ;; esac
exit "$rc"
