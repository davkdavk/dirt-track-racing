#!/bin/sh
# Installs or updates the Dirt Track server on a Linux machine with systemd, such as an Orange Pi:  sudo sh install.sh
# To take it off again:  sudo sh install.sh remove
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
PLACE=/opt/dirttrack-server
UNIT=/etc/systemd/system/dirttrack.service

[ "$(id -u)" = 0 ] || { echo "Run it like this:  sudo sh install.sh"; exit 1; }
command -v systemctl >/dev/null || { echo "This machine has no systemd. Start the server by hand:  python3 dirttrack_server.py"; exit 1; }

if [ "$1" = remove ]; then
	systemctl disable --now dirttrack 2>/dev/null || true
	rm -rf "$UNIT" "$PLACE" /usr/local/bin/dirttrack
	systemctl daemon-reload
	echo "The Dirt Track server is gone."
	exit 0
fi

if ! command -v python3 >/dev/null; then
	echo "Installing Python"
	apt-get update && apt-get install -y python3
fi
python3 -c 'import sys; sys.exit(sys.version_info < (3, 7))' || { echo "It needs Python 3.7 or later."; exit 1; }

mkdir -p "$PLACE"
cp "$HERE/dirttrack_server.py" "$PLACE/"
# An update leaves the settings alone.
[ -f "$PLACE/server.ini" ] || cp "$HERE/server.ini" "$PLACE/"
# Leadfoot came later. Only where the list of games was never changed.
sed -i 's/^games = dtr1, dtr2$/games = dtr1, dtr2, leadfoot/' "$PLACE/server.ini"
chmod 755 "$PLACE"
chmod 644 "$PLACE/dirttrack_server.py" "$PLACE/server.ini"

# It needs the network and its own folder, and gets nothing else of this machine.
LOCK="CapabilityBoundingSet=
ProtectSystem=strict
PrivateDevices=yes
ProtectKernelTunables=yes
ProtectKernelModules=yes
ProtectControlGroups=yes
ProtectClock=yes
ProtectHostname=yes
RestrictNamespaces=yes
RestrictRealtime=yes
RestrictSUIDSGID=yes
LockPersonality=yes
RestrictAddressFamilies=AF_INET AF_INET6 AF_UNIX AF_NETLINK
SystemCallArchitectures=native
SystemCallFilter=@system-service
SystemCallErrorNumber=EPERM"

write_unit() {
cat > "$UNIT" <<END
[Unit]
Description=Dirt Track server
After=network-online.target
Wants=network-online.target

[Service]
ExecStart=$(command -v python3) $PLACE/dirttrack_server.py $PLACE/server.ini
Restart=always
RestartSec=5
DynamicUser=yes
StateDirectory=dirttrack
RuntimeDirectory=dirttrack
RuntimeDirectoryMode=0700
ProtectHome=yes
NoNewPrivileges=yes
MemoryMax=256M
TasksMax=32
$1

[Install]
WantedBy=multi-user.target
END
}
write_unit "$LOCK"

# So that you can say:  sudo dirttrack list
printf '#!/bin/sh\nexec python3 %s --tell "$@"\n' "$PLACE/dirttrack_server.py" > /usr/local/bin/dirttrack
chmod 755 /usr/local/bin/dirttrack

# Only where a firewall is on.
if command -v ufw >/dev/null && ufw status | grep -q "Status: active"; then
	ufw allow 8810/tcp && ufw allow 8810/udp && ufw allow 8710/udp && ufw allow 8090/tcp
fi

systemctl daemon-reload
systemctl enable dirttrack >/dev/null 2>&1
systemctl restart dirttrack
sleep 3
if ! systemctl is-active --quiet dirttrack; then
	# An older system may not know all of that. Then without it, as before.
	write_unit ""
	systemctl daemon-reload
	systemctl restart dirttrack
	sleep 3
	systemctl is-active --quiet dirttrack && echo "Note: this system does not take the tighter lock on the server. It runs without it."
fi
if systemctl is-active --quiet dirttrack; then
	IP=$(hostname -I 2>/dev/null | cut -d' ' -f1)
	echo
	echo "The Dirt Track server is running, and will start with this machine."
	echo "Its address:  $IP"
	echo "Who is on:    http://$IP:8090"
	echo "Settings:     $PLACE/server.ini"
	echo "Send a player away, or keep one out:  sudo dirttrack"
else
	echo "It did not start. This is what it said:"
	journalctl -u dirttrack -n 15 --no-pager
	exit 1
fi
