"""Classify strace network evidence; never claim enforced isolation."""

import ipaddress
import re


def classify(trace):
    external = []
    unknown = []
    local = 0
    for line in trace.splitlines():
        if not re.search(r"\b(connect|sendto|sendmsg|sendmmsg|bind)\(", line):
            continue
        if "AF_UNIX" in line or "AF_LOCAL" in line:
            local += 1
            continue
        if "AF_INET" not in line:
            if "NULL" not in line or "AF_" in line:
                unknown.append(line)
            continue
        addresses = re.findall(r'inet_addr\("([^"]+)"\)|inet_pton\(AF_INET6?, "([^"]+)"', line)
        if not addresses:
            unknown.append(line)
            continue
        for pair in addresses:
            try:
                address = ipaddress.ip_address(next(value for value in pair if value))
                mapped = getattr(address, "ipv4_mapped", None)
                if (mapped or address).is_loopback:
                    local += 1
                elif "bind(" in line and address.is_unspecified:
                    unknown.append(line)
                else:
                    external.append(line)
            except ValueError:
                unknown.append(line)
    return {
        "status": "external_observed" if external else
                  "inconclusive" if unknown else "no_external_observed",
        "local_address_count": local,
        "external_count": len(external),
        "unknown_count": len(unknown),
        "external_examples": external[:5],
        "unknown_examples": unknown[:5],
        "enforced": False,
    }
