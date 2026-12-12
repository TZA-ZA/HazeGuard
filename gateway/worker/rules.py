"""Analysis rules for HazeGuard: moving average, fan control with hysteresis,
and sequence tracking to count lost messages."""

from collections import deque


class MovingAverage:
    """Average of the last `size` readings."""

    def __init__(self, size=5):
        self.values = deque(maxlen=size)

    def add(self, value):
        self.values.append(float(value))
        return self.value

    @property
    def value(self):
        if not self.values:
            return None
        return sum(self.values) / len(self.values)


class FanController:
    """Turns the fan on when either average crosses its ON threshold, and off
    only when both averages are back under their OFF thresholds. The gap
    between ON and OFF stops the fan flapping around one value."""

    def __init__(self, pm_on=55.0, pm_off=45.0, co2_on=1000.0, co2_off=900.0):
        if pm_off >= pm_on or co2_off >= co2_on:
            raise ValueError("OFF thresholds must be below ON thresholds")
        self.pm_on, self.pm_off = pm_on, pm_off
        self.co2_on, self.co2_off = co2_on, co2_off
        self.fan_on = False

    def update(self, pm_avg, co2_avg):
        """Returns (fan_on, reason) when the state changes, otherwise None."""
        pm_high = pm_avg is not None and pm_avg > self.pm_on
        co2_high = co2_avg is not None and co2_avg > self.co2_on
        pm_clear = pm_avg is None or pm_avg < self.pm_off
        co2_clear = co2_avg is None or co2_avg < self.co2_off

        if not self.fan_on and (pm_high or co2_high):
            self.fan_on = True
            reasons = []
            if pm_high:
                reasons.append(f"PM2.5 avg {pm_avg:.1f} > {self.pm_on:g}")
            if co2_high:
                reasons.append(f"CO2 avg {co2_avg:.0f} > {self.co2_on:g}")
            return True, "; ".join(reasons)

        if self.fan_on and pm_clear and co2_clear:
            self.fan_on = False
            return False, "PM2.5 and CO2 back under OFF thresholds"

        return None


class SequenceTracker:
    """Counts gaps in each node's `seq` numbers. A seq lower than the last one
    means the node rebooted (or a QoS 1 duplicate), so tracking restarts."""

    def __init__(self):
        self.last = {}
        self.missing = {}

    def check(self, node, seq):
        """Returns how many messages were missing just before this one."""
        seq = int(seq)
        prev = self.last.get(node)
        gap = 0
        if prev is not None and seq > prev + 1:
            gap = seq - prev - 1
        if prev is None or seq > prev:
            self.last[node] = seq
        elif seq < prev:
            # reboot: start counting again from here
            self.last[node] = seq
        self.missing[node] = self.missing.get(node, 0) + gap
        return gap
