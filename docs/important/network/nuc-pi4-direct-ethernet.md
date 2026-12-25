# NUC ↔ Pi 4 direct Ethernet — runbook

> **Summary:** The NUC (`lamnt45-NUC10i5FNH`) and the Pi 4 (`rpi4-sap`) are joined by a dedicated
> `192.168.100.0/24` Ethernet segment with **no DHCP and no gateway**. The NUC is `192.168.100.3`,
> the Pi is `192.168.100.2`. Both NetworkManager profiles are static and `autoconnect`.
> **EEE is disabled on both NICs** — re-enabling it causes 70–87 % packet loss.
> From the NUC, `ssh pi4e` reaches the Pi over this link.
>
> **The NUC is no longer on Tailscale** (logged out and state deleted 2026-11-18). From the Mac it
> is reached `Mac → pp → Pi 4 → wire` with `ssh nuc` / `ssh nuce`; from `pp`, `ssh nuc` uses the
> same Pi 4 relay. Tailscale remains on the Pi 4, which is the relay's tailnet entry point.

**Last verified:** 2026-11-18
**Machines:** NUC `lamnt45-NUC10i5FNH` (Ubuntu 24.04.3 LTS), Pi 4 `rpi4-sap` (Debian 13 trixie)
**Session log:** 2026-11-18 NUC ↔ Pi 4 direct Ethernet (in xdgg-private: docs/plans/2026/11/18/2026-11-18-nuc-pi4-direct-ethernet-link.md)

## Current state

| Item | NUC | Pi 4 |
|---|---|---|
| Ethernet interface | `eno1` (`1c:69:7a:68:c8:05`) | `eth0` (`dc:a6:32:63:04:c7`) |
| Ethernet address | `192.168.100.3/24` | `192.168.100.2/24` |
| Link | 1 Gbps, full duplex | 1 Gbps, full duplex |
| NetworkManager profile | `Wired connection 1` — UUID `8a9314ae-9b4e-3532-9ac7-c4255577c957` | `Wired connection 1` — UUID `f4b7855b-73bb-3cf8-bcf9-85c247c7e714` |
| EEE | disabled (`ethtool.eee-enabled off`) | disabled (`ethtool.eee-enabled off`) |
| Wi-Fi (default route) | `wlp0s20f3` `172.16.24.92/22`, gw `172.16.24.1` | `wlan0` `172.16.24.17/22`, gw `172.16.24.1` |
| Tailscale | **removed** (logged out, state deleted 2026-11-18) | `100.101.105.61` |
| SSH alias from the NUC | `pi4e` → `192.168.100.2` (user `lamnt45`) | — |
| SSH alias from the Mac | `nuc` / `nuce` → `192.168.100.3` via `pi4pp` | `pi4` (Tailscale) / `pi4e` (wire) |

Routing rule: only `192.168.100.0/24` is routed over Ethernet. The default route stays on Wi-Fi
(`metric 600`). The NUC's Ethernet profile has **no gateway** and `ipv4.never-default yes`; the Pi's
profile also has no gateway. Neither can black-hole internet traffic.

## SSH from the NUC

`~/.ssh/config` on the NUC contains:

```sshconfig
Host pi4e
    HostName 192.168.100.2 # ethernet
    Port 22
    User lamnt45
```

The pre-existing `Host pi4` alias points at the Tailscale name `rpi4-sap`, **not** the Ethernet
address. Use `pi4e` when you specifically want the wire.

```console
nuc$ ssh pi4e 'hostname; whoami; echo $SSH_CLIENT'
rpi4-sap
lamnt45
client=192.168.100.3 45748 22
```

`client=192.168.100.3` is the proof that the session used `eno1`, not Wi-Fi or Tailscale.

Key auth: the NUC's `~/.ssh/id_ed25519` is in the Pi's `~/.ssh/authorized_keys`. The Pi's host key
for `192.168.100.2` is in the NUC's `known_hosts` (line 37 at the time of writing).

## SSH from the Mac / `pp` (no Tailscale on the NUC)

The NUC has no tailnet address anymore. The Mac reaches it by relaying through `pp` and the Pi 4:

```
Mac ── Tailscale ──► Pi 4 (rpi4-sap) ──adb 9622──► pp
                       │
                       └── Ethernet ──► NUC 192.168.100.3
```

The Mac's `~/.ssh/config`:

```sshconfig
# mac -> pp -> pi4 (adb forward on 9622) -> ethernet -> nuc
Host pi4pp
    HostName localhost
    Port 9622
    User lamnt45
    ProxyJump pp

Host nuc # notifyhub
    HostName 192.168.100.3 # ethernet via pi4 (was tailscale "nuc")
    User lamnt45
    ProxyJump pi4pp

Host nuce                    # explicit alias for the same chain
    HostName 192.168.100.3
    User lamnt45
    ProxyJump pi4pp
```

`ProxyJump` relays TCP only: the Mac authenticates to the NUC with its own key
(`~/.ssh/id_rsa`, already authorised). `pp` has the same shape on its side:

```sshconfig
Host pi4
    HostName localhost
    Port 9622
    User lamnt45

Host nuc
    HostName 192.168.100.3 # ethernet via pi4 (was tailscale)
    User lamnt45
    ProxyJump pi4
```

`pp`'s RSA key is also in the NUC's `authorized_keys`, so `pp$ ssh nuc` works.

Checks:

```bash
# Mac
ssh -G nuc | grep -E '^(hostname|user|proxyjump) '   # 192.168.100.3 / lamnt45 / pi4pp
ssh nuc 'hostname; echo from=$SSH_CLIENT'            # from=192.168.100.2  -> the wire
ssh nuce hostname                                    # same chain

# pp
ssh nuc 'hostname'
```

Note: `Host` blocks are evaluated in file order and the **first** value wins. A
stale top-of-file `Host nuc` (`HostName nuc`) will silently override a later
block; run `ssh -G nuc` after any edit.

## Configuration (how it is persisted)

### NUC (netplan-backed NetworkManager)

Active profile:

```bash
sudo nmcli connection modify "Wired connection 1" \
	ipv4.method manual \
	ipv4.addresses 192.168.100.3/24 \
	ipv4.gateway "" \
	ipv4.dns "" \
	ipv4.never-default yes \
	connection.autoconnect yes \
	ethtool.eee-enabled no
sudo nmcli connection up "Wired connection 1"
```

Persistence on Ubuntu is two-layered:

- `/etc/netplan/90-NM-8a9314ae-9b4e-3532-9ac7-c4255577c957.yaml` — the static address,
  `dhcp6: true`, and the `networkmanager.passthrough` values (`ethtool.eee-enabled: "false"`,
  `ipv4.never-default: "true"`, `connection.autoconnect-priority: "-999"`).
- `/run/NetworkManager/system-connections/netplan-NM-8a9314ae-9b4e-3532-9ac7-c4255577c957.nmconnection`
  — the runtime keyfile generated from that YAML.

Check both after any change:

```bash
nmcli -f connection.id,ipv4.method,ipv4.addresses,ipv4.never-default,ethtool.eee-enabled \
	connection show "Wired connection 1"
sudo netplan get | sed -n '/ethernets:/,/wifis:/p'
```

### Pi 4 (plain NetworkManager keyfile)

`/etc/NetworkManager/system-connections/Wired connection 1.nmconnection` (relevant settings; the live
file also carries `type=ethernet`, an empty `[ethernet]` section, and a `timestamp=` line;
`autoconnect` and `ipv4.never-default` take their defaults, `yes` and `no`):

```ini
[connection]
id=Wired connection 1
uuid=f4b7855b-73bb-3cf8-bcf9-85c247c7e714
autoconnect-priority=-999
interface-name=eth0

[ethtool]
eee-enabled=false

[ipv4]
address1=192.168.100.2/24
method=manual

[ipv6]
addr-gen-mode=default
method=auto
```

The address was already static before this work; only `ethtool.eee-enabled=false` and the
reactivation were new.

## Why EEE must stay off

EEE (802.3az, Energy-Efficient Ethernet) was `enabled - active` on both NICs. The symptom was:

- 70–87 % ICMP loss in the Pi → NUC direction (NUC → Pi could be clean at the same time),
- occasional RTT of **1206 ms** on a 1 Gbps link,
- `Destination Host Unreachable` errors from ARP timeouts,
- **zero** `rx_errors` / `tx_errors` / CRC counters.

Disabling EEE on both ends produced 0 % loss and 0.2–0.6 ms RTT. The Pi 4's `bcmgenet` driver is a
known offender; the NUC's `e1000e` advertised EEE to it.

```bash
# inspect (both hosts)
sudo ethtool --show-eee eno1     # NUC
sudo ethtool --show-eee eth0     # Pi 4

# live fix (both hosts; persisted separately in the NM profile)
sudo ethtool --set-eee eno1 eee off
sudo ethtool --set-eee eth0 eee off
```

Do **not** re-enable EEE "to save power" without re-running the two-direction ping test. If it is
ever re-enabled, expect asymmetric loss that looks like a routing or firewall bug.

## Verification and troubleshooting ladder

Run from the NUC unless noted.

```bash
# 1. Is the link up at the expected speed?
cat /sys/class/net/eno1/carrier /sys/class/net/eno1/speed   # 1 1000
ip -brief addr show eno1                                     # 192.168.100.3/24
ip route get 192.168.100.2                                   # dev eno1 src 192.168.100.3

# 2. Does Layer 2 work?
ping -c 3 192.168.100.2
ip neigh show dev eno1                                       # lladdr 1c:69:7a:68:c8:05 REACHABLE

# 3. Is EEE off?
sudo ethtool --show-eee eno1 | head -2                       # EEE status: disabled

# 4. Is the profile healthy?
nmcli -t -f DEVICE,STATE,CONNECTION device status | grep eno1
nmcli -f ipv4.method,ipv4.addresses,ipv4.never-default,ethtool.eee-enabled \
	connection show "Wired connection 1"

# 5. Does SSH use the wire?
ssh -G pi4e | grep -E '^(hostname|user|port) '
ssh pi4e 'echo $SSH_CLIENT'                                  # client=192.168.100.3 ...
```

From the Pi 4:

```bash
ping -c 20 -i 0.2 192.168.100.3
ip -brief addr show eth0
ip route get 192.168.100.3
sudo ethtool --show-eee eth0 | head -2
```

### Symptom → likely cause

| Symptom | Check | Fix |
|---|---|---|
| `ping` 100 % loss, `eno1` has no `192.168.100.x` address | `ip -brief addr show eno1`; `nmcli connection show "Wired connection 1"` | `sudo nmcli connection up "Wired connection 1"`; confirm `ipv4.method manual` |
| ARP never resolves (`Destination Host Unreachable`, `ip neigh` `FAILED`) | `cat /sys/class/net/eno1/carrier`; cable/port | Re-seat the cable; check both LEDs; confirm both ends are `UP` |
| 70–87 % loss, low RTT on the packets that arrive, zero error counters | `sudo ethtool --show-eee eno1` | `ethtool --set-eee … off` on both ends, then re-test |
| One direction clean, the other lossy | Test both directions | Check EEE / power saving / cable pair before firewalls |
| `ssh pi4e` times out but `ping 192.168.100.2` works | `ss -ltn \| grep :22` on the Pi; `ip route get 192.168.100.2` on the NUC | Check `sshd` on the Pi; check the Pi's firewall; verify ARP |
| `ssh pi4e` uses Wi-Fi/Tailscale instead of the wire | `ssh -G pi4e`; `echo $SSH_CLIENT` on the Pi | Confirm `HostName 192.168.100.2` in the NUC's `~/.ssh/config`; check for a conflicting `Host *` or `Match` rule |
| Internet stops after changing the Ethernet profile | `ip route \| grep default` | Remove the gateway / set `ipv4.never-default yes`; default must stay on Wi-Fi |

## Recovery / rollback

The Ethernet link is optional for normal operation; Wi-Fi remains available on both hosts. The
NUC's Tailscale was **removed** on 2026-11-18 (`tailscaled` masked, `/var/lib/tailscale` deleted).
Rejoining would require `sudo systemctl unmask tailscaled && sudo systemctl enable --now tailscaled
&& sudo tailscale up`, and then re-authorising the SSH aliases that relied on the old address.

```bash
# Bounce the link without touching Wi-Fi
sudo nmcli connection down "Wired connection 1" && \
sudo nmcli connection up "Wired connection 1"

# Roll back the NUC to DHCP (NOT recommended on a point-to-point link)
sudo nmcli connection modify "Wired connection 1" ipv4.method auto ipv4.addresses ""
sudo nmcli connection up "Wired connection 1"

# Re-enable EEE (NOT recommended; re-run the two-direction ping test afterward)
sudo nmcli connection modify "Wired connection 1" ethtool.eee-enabled yes
sudo nmcli connection up "Wired connection 1"
```

`nmcli device reapply eno1` **cannot** apply `ethtool` changes (it fails with
`Can't reapply any changes to 'ethtool' setting`). Always reactivate the profile.

If the NUC profile was added by hand with `ip addr add`, NetworkManager may show the device as
`connected (externally)`. `nmcli connection up "Wired connection 1"` takes ownership; a
`nmcli device disconnect` first is unnecessary and fails with `Device is not active`.

## Pi 4 notes

- Host: `rpi4-sap`, Raspberry Pi 4 Model B Rev 1.1, Debian 13 (trixie), kernel
  `6.18.34+rpt-rpi-v8`.
- `sshd` listens on `0.0.0.0:22` (and `[::]:22`); password and public-key auth are enabled.
- VNC is **not currently active**: `wayvnc.service` is installed but `disabled` / `inactive`, and
  nothing listens on `:5900`. The host doc is `VNC/pi4/README.md` in xdgg-private.
- The Pi's `wlan0` is the default route; `eth0` is only for the `192.168.100.0/24` link.

## What not to do

1. **Do not add a default gateway to `192.168.100.0/24`.** It would compete with Wi-Fi for internet
   traffic and can black-hole it. The subnet is host-to-host only.
2. **Do not switch `eno1` back to DHCP** unless a DHCP server is intentionally added to the link.
   There is none today.
3. **Do not re-enable EEE** without verifying 0 % loss in both directions.
4. **Do not use `ping nuc` or `ping pi4` to test this link.** Those names are SSH aliases, not DNS
   names; `nuc` now follows a three-hop SSH chain and `pi4` still resolves to the Tailscale name
   `rpi4-sap`. Use `192.168.100.3` / `192.168.100.2`, or `ssh pi4e` and check `$SSH_CLIENT`.
5. **Do not diagnose from one direction.** Asymmetric loss was the key signal here.

## Related

- Session log: static link, EEE, and `pi4e` (xdgg-private: docs/plans/2026/11/18/2026-11-18-nuc-pi4-direct-ethernet-link.md)
- Session log: NUC off Tailscale + ClipCascade decommission (xdgg-private: docs/plans/2026/11/18/2026-11-18-nuc-off-tailscale-and-clipcascade-decommission.md)
- VNC module index (xdgg-private: VNC/README.md)
- NUC host doc, x11vnc on :0 (xdgg-private: VNC/nuc/nuc-vnc.md)
- Pi 4 host doc (xdgg-private: VNC/pi4/README.md)

ClipCascade deployment docs live in the separate checkout:
`~/git/ClipCascade/docs/important/high-availability/README.md` (NUC removed,
Pi 4 is the sole server as of 2026-11-18).
