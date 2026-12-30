#pragma once

#include <QFile>
#include <QMap>
#include <sched.h>

namespace CpuAffinity {

// Use scheduler capacities from sysfs. Unknown or uniform capacities keep the
// caller's affinity unchanged. This does not alter clocks, voltage or governors.
inline QList<int> preferred(const QMap<int, int> &capacities)
{
    int smallest = 0, largest = 0;
    for (auto capacity : capacities) {
        if (capacity <= 0 || capacity > 1024) return {};
        if (!smallest || capacity < smallest) smallest = capacity;
        largest = qMax(largest, capacity);
    }
    if (!smallest || smallest == largest) return {};
    QList<int> result;
    for (auto it = capacities.cbegin(); it != capacities.cend(); ++it)
        if (it.value() == largest) result.append(it.key());
    return result;
}

inline void apply()
{
    cpu_set_t allowed, selected;
    CPU_ZERO(&allowed);
    CPU_ZERO(&selected);
    if (::sched_getaffinity(0, sizeof(allowed), &allowed)) {
        qInfo("ORCA CPU: GUI affinity unchanged, allowed CPU set unavailable");
        return;
    }
    QMap<int, int> capacities;
    for (int cpu = 0; cpu < CPU_SETSIZE; ++cpu) {
        if (!CPU_ISSET(cpu, &allowed)) continue;
        QFile file(QStringLiteral("/sys/devices/system/cpu/cpu%1/cpu_capacity").arg(cpu));
        bool valid = false;
        const auto capacity = file.open(QFile::ReadOnly) ? file.read(32).trimmed().toInt(&valid) : 0;
        capacities.insert(cpu, valid ? capacity : 0);
    }
    const auto cpus = preferred(capacities);
    if (cpus.isEmpty()) {
        qInfo("ORCA CPU: GUI affinity unchanged, heterogeneous capacities unavailable");
        return;
    }
    for (int cpu : cpus) CPU_SET(cpu, &selected);
    if (::sched_setaffinity(0, sizeof(selected), &selected))
        qInfo("ORCA CPU: GUI affinity unchanged, scheduler rejected the request");
    else
        qInfo("ORCA CPU: GUI uses %lld of %lld allowed CPUs with highest scheduler capacity",
              static_cast<long long>(cpus.size()), static_cast<long long>(capacities.size()));
}

} // namespace CpuAffinity
