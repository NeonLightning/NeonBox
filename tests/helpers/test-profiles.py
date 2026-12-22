import subprocess
import sys

def render(*args, netplan=False, interfaces=False):
    op = "interfaces" if interfaces else "netplan" if netplan else "networkd"
    p = subprocess.run([sys.argv[1], op, *args], capture_output=True, text=True)
    if p.returncode:
        raise ValueError(p.stderr)
    return p.stdout

manual = ("eth0", "192.0.2.5/24", "192.0.2.1", "192.0.2.2 192.0.2.3")
static = render(*manual)
assert "Gateway=192.0.2.1" in static and static.count("DNS=") == 2
assert 'via: "192.0.2.1"' in render(*manual, netplan=True)
dhcp = render("eth0", "", "", "")
assert "DHCP=ipv4" in dhcp
for args in [("../*", "", "", ""), ("lo", "", "", ""), ("eth0", "", "", "1.1.1.1\n[Match]"),
             ("eth0", "192.0.2.0/24", "", ""), ("eth0", "192.0.2.5/24", "192.0.3.1", "")]:
    try:
        render(*args)
        raise AssertionError(args)
    except ValueError:
        pass
dual = (*manual, "2001:db8::20/64", "fe80::1")
assert "Gateway=fe80::1" in render(*dual)
assert "inet6 static" in render(*dual, interfaces=True)
assert "2001:db8::20/64" in render(*dual, netplan=True)
for bad in [("::1/64", ""), ("2001:db8::1/64", "2001:db9::1"), ("::/0", "")]:
    try:
        render(*manual, *bad)
        raise AssertionError(bad)
    except ValueError:
        pass
print("Isolated network profiles passed")
