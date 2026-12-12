import pytest

from rules import FanController, MovingAverage, SequenceTracker


def test_moving_average_uses_last_five():
    avg = MovingAverage(5)
    for v in [10, 20, 30, 40, 50, 60]:
        avg.add(v)
    assert avg.value == 40  # (20+30+40+50+60)/5


def test_fan_turns_on_above_pm_threshold():
    fan = FanController()
    assert fan.update(50, 600) is None
    on, reason = fan.update(56, 600)
    assert on is True and "PM2.5" in reason


def test_fan_stays_on_inside_hysteresis_band():
    fan = FanController()
    fan.update(60, 600)
    assert fan.update(50, 600) is None   # between 45 and 55: no change
    assert fan.fan_on is True
    on, _ = fan.update(44, 600)
    assert on is False


def test_fan_needs_both_clear_to_turn_off():
    fan = FanController()
    fan.update(60, 1100)
    assert fan.update(40, 950) is None   # CO2 still above OFF threshold
    on, _ = fan.update(40, 850)
    assert on is False


def test_co2_alone_can_trigger():
    fan = FanController()
    on, reason = fan.update(None, 1200)
    assert on is True and "CO2" in reason


def test_bad_thresholds_rejected():
    with pytest.raises(ValueError):
        FanController(pm_on=50, pm_off=55)


def test_sequence_gap_counted():
    s = SequenceTracker()
    assert s.check("node1", 1) == 0
    assert s.check("node1", 2) == 0
    assert s.check("node1", 5) == 2
    assert s.missing["node1"] == 2


def test_duplicate_and_reboot_do_not_count_as_loss():
    s = SequenceTracker()
    s.check("node1", 10)
    assert s.check("node1", 10) == 0   # QoS 1 duplicate
    assert s.check("node1", 1) == 0    # node rebooted
    assert s.check("node1", 2) == 0
    assert s.missing["node1"] == 0
