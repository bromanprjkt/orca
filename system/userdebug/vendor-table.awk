# Convert pinned lpdump text to one read-only vendor dm-linear table.
# Input stays in a pipe. Never print unrelated metadata or firmware contents.
function reject() { invalid = 1; exit 1 }
function uint(value) {
    return value ~ /^[0-9]+$/ && length(value) <= 15 && value + 0 <= 4398046511104
}
BEGIN {
    if (want !~ /^vendor_[ab]$/ || backing !~ /^\/dev\/sd[a-z]+[0-9]+$/ ||
        !uint(limit) || limit + 0 <= 0 || slot !~ /^[01]$/) reject()
}
/^Slot / {
    if ($0 != "Slot " slot ":" || slots++) reject()
    next
}
/^Header flags:/ {
    if ($0 !~ /^Header flags: (none|virtual_ab_device)$/ || headers++) reject()
    next
}
/^Partition table:$/ { if (parts++) reject(); phase = 1; next }
/^Super partition layout:$/ { phase = 0; extents = 0; next }
/^Block device table:$/ { if (blocks++) reject(); phase = 2; next }
/^Group table:$/ { phase = 3; next }
/^[[:space:]]*-+[[:space:]]*$/ { extents = 0; next }
phase == 1 && $1 == "Name:" {
    if (NF != 2) reject()
    selected = ($2 == want)
    if (selected && matches++) reject()
    attributes = 0
    extents = 0
    next
}
phase == 1 && selected && $1 == "Attributes:" {
    if (NF != 2 || $2 != "readonly" || attributes++) reject()
    next
}
phase == 1 && selected && $1 == "Extents:" {
    if (NF != 1 || attributes != 1) reject()
    extents = 1
    next
}
phase == 1 && selected && extents && NF {
    if (NF != 6 || !uint($1) || $2 != ".." || !uint($3) || $4 != "linear" ||
        $5 != "super" || !uint($6) || $1 + 0 != logical || $3 + 0 < logical || count >= 128) reject()
    size = $3 + 1 - logical
    physical = $6 + 0
    if (size <= 0 || logical + size > limit || physical + size > limit) reject()
    for (i = 1; i <= count; i++)
        if (physical < ends[i] && physical + size > starts[i]) reject()
    count++
    starts[count] = physical
    ends[count] = physical + size
    table[count] = sprintf("%.0f %.0f linear %s %.0f", logical, size, backing, physical)
    logical += size
    next
}
phase == 2 && $1 == "Partition" && $2 == "name:" {
    if (NF != 3 || $3 != "super" || devices++) reject()
    next
}
phase == 2 && $1 == "First" && $2 == "sector:" {
    if (NF != 3 || !uint($3) || firsts++) reject()
    first = $3 + 0
    next
}
phase == 2 && $1 == "Size:" {
    if (NF != 3 || $2 !~ /^[0-9]+$/ || length($2) > 16 || $3 != "bytes" || sizes++) reject()
    bytes = $2 + 0
    next
}
phase == 2 && $1 == "Flags:" {
    if (NF != 2 || $2 != "none" || flags++) reject()
    next
}
END {
    if (invalid || slots != 1 || headers != 1 || parts != 1 || blocks != 1 || matches != 1 ||
        !count || devices != 1 || firsts != 1 || sizes != 1 || flags != 1 || bytes != limit * 512) exit 1
    for (i = 1; i <= count; i++) if (starts[i] < first) exit 1
    for (i = 1; i <= count; i++) print table[i]
}
