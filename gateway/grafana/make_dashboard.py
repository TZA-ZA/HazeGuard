"""Generates dashboards/hazeguard.json. Edit here, then run:
    python3 make_dashboard.py
"""

import json
from pathlib import Path

DS = {"type": "influxdb", "uid": "influxdb"}


def flux(measurement, fields, node=None, extra="", window=True):
    field_filter = " or ".join(f'r._field == "{f}"' for f in fields)
    node_filter = f' and r.node == "{node}"' if node else ""
    q = (
        'from(bucket: "air")\n'
        "  |> range(start: v.timeRangeStart, stop: v.timeRangeStop)\n"
        f'  |> filter(fn: (r) => r._measurement == "{measurement}"{node_filter})\n'
        f"  |> filter(fn: (r) => {field_filter})\n"
    )
    if extra:
        q += extra
    else:
        q += '  |> keep(columns: ["_time", "_value", "_field"])\n'
    return q


def target(query, ref="A"):
    return {"refId": ref, "datasource": DS, "query": query}


def thresholds(steps):
    return {"mode": "absolute",
            "steps": [{"color": c, "value": v} for v, c in steps]}


panels = []


def add(panel, x, y, w, h):
    panel["gridPos"] = {"x": x, "y": y, "w": w, "h": h}
    panel["id"] = len(panels) + 1
    panel["datasource"] = DS
    panels.append(panel)


pm_steps = [(None, "green"), (35, "yellow"), (55, "orange"), (150, "red")]

# Row 1: headline numbers
add({
    "type": "gauge",
    "title": "Outdoor PM2.5 (5-sample average)",
    "targets": [target(flux("air", ["pm25_avg"], "node1", extra=(
        '  |> last()\n  |> keep(columns: ["_value"])\n')))],
    "fieldConfig": {"defaults": {"unit": "conμgm3", "min": 0, "max": 200,
                                 "decimals": 1,
                                 "thresholds": thresholds(pm_steps)},
                    "overrides": []},
    "options": {"showThresholdMarkers": True, "showThresholdLabels": True,
                "reduceOptions": {"calcs": ["lastNotNull"]}},
}, 0, 0, 6, 8)

add({
    "type": "stat",
    "title": "Indoor CO2 (5-sample average)",
    "targets": [target(flux("air", ["co2_avg"], "node2", extra=(
        '  |> last()\n  |> keep(columns: ["_value"])\n')))],
    "fieldConfig": {"defaults": {"unit": "ppm", "decimals": 0,
                                 "thresholds": thresholds([(None, "green"), (900, "yellow"), (1000, "red")])},
                    "overrides": []},
    "options": {"colorMode": "background", "graphMode": "none",
                "reduceOptions": {"calcs": ["lastNotNull"]}},
}, 6, 0, 5, 8)

add({
    "type": "stat",
    "title": "Fan",
    "targets": [target(
        'from(bucket: "air")\n'
        "  |> range(start: -30d)\n"
        '  |> filter(fn: (r) => r._measurement == "actuation" and r._field == "fan")\n'
        "  |> last()\n"
        '  |> keep(columns: ["_value"])\n')],
    "fieldConfig": {"defaults": {
        "mappings": [{"type": "value", "options": {
            "0": {"text": "OFF", "color": "green"},
            "1": {"text": "ON", "color": "red"}}}],
        "thresholds": thresholds([(None, "green"), (1, "red")])},
        "overrides": []},
    "options": {"colorMode": "background", "graphMode": "none",
                "reduceOptions": {"calcs": ["lastNotNull"]}},
}, 11, 0, 4, 8)

add({
    "type": "stat",
    "title": "End-to-end latency (mean, live readings)",
    "targets": [target(flux("air", ["latency_ms"], extra=(
        '  |> group()\n  |> mean()\n  |> keep(columns: ["_value"])\n')))],
    "fieldConfig": {"defaults": {"unit": "ms", "decimals": 0,
                                 "thresholds": thresholds([(None, "green"), (2000, "red")])},
                    "overrides": []},
    "options": {"colorMode": "value", "graphMode": "none",
                "reduceOptions": {"calcs": ["lastNotNull"]}},
}, 15, 0, 5, 4)

add({
    "type": "stat",
    "title": "Messages lost",
    "targets": [target(
        'from(bucket: "air")\n'
        "  |> range(start: v.timeRangeStart, stop: v.timeRangeStop)\n"
        '  |> filter(fn: (r) => r._measurement == "health" and r._field == "missing_total")\n'
        "  |> last()\n"
        "  |> group()\n"
        "  |> sum()\n"
        '  |> keep(columns: ["_value"])\n')],
    "fieldConfig": {"defaults": {"decimals": 0,
                                 "thresholds": thresholds([(None, "green"), (1, "red")])},
                    "overrides": []},
    "options": {"colorMode": "background", "graphMode": "none",
                "reduceOptions": {"calcs": ["lastNotNull"]}},
}, 20, 0, 4, 4)

add({
    "type": "stat",
    "title": "Nodes online",
    "targets": [target(
        'from(bucket: "air")\n'
        "  |> range(start: -30d)\n"
        '  |> filter(fn: (r) => r._measurement == "status" and r._field == "online")\n'
        "  |> last()\n"
        '  |> map(fn: (r) => ({_time: r._time, _value: r._value, node: r.node}))\n'
        '  |> group()\n'
        '  |> pivot(rowKey: ["_time"], columnKey: ["node"], valueColumn: "_value")\n')],
    "fieldConfig": {"defaults": {
        "mappings": [{"type": "value", "options": {
            "0": {"text": "offline", "color": "red"},
            "1": {"text": "online", "color": "green"}}}],
        "thresholds": thresholds([(None, "red"), (1, "green")])},
        "overrides": []},
    "options": {"colorMode": "background", "graphMode": "none", "textMode": "value_and_name",
                "reduceOptions": {"calcs": ["lastNotNull"], "fields": "/node/"}},
}, 15, 4, 9, 4)

# Row 2: trends
add({
    "type": "timeseries",
    "title": "Outdoor PM2.5: raw and moving average",
    "targets": [target(flux("air", ["pm25", "pm25_avg"], "node1"))],
    "fieldConfig": {"defaults": {
        "unit": "conμgm3",
        "custom": {"thresholdsStyle": {"mode": "dashed"}, "lineWidth": 2},
        "thresholds": thresholds([(None, "transparent"), (45, "green"), (55, "red")])},
        "overrides": []},
    "options": {"legend": {"displayMode": "list", "placement": "bottom"},
                "tooltip": {"mode": "multi"}},
}, 0, 8, 12, 9)

add({
    "type": "timeseries",
    "title": "Indoor CO2: raw and moving average",
    "targets": [target(flux("air", ["co2", "co2_avg"], "node2"))],
    "fieldConfig": {"defaults": {
        "unit": "ppm",
        "custom": {"thresholdsStyle": {"mode": "dashed"}, "lineWidth": 2},
        "thresholds": thresholds([(None, "transparent"), (900, "green"), (1000, "red")])},
        "overrides": []},
    "options": {"legend": {"displayMode": "list", "placement": "bottom"},
                "tooltip": {"mode": "multi"}},
}, 12, 8, 12, 9)

# Row 3: context
add({
    "type": "timeseries",
    "title": "Outdoor temperature and humidity",
    "targets": [target(flux("air", ["temp", "hum"], "node1"))],
    "fieldConfig": {"defaults": {"custom": {"lineWidth": 2}},
                    "overrides": [
                        {"matcher": {"id": "byName", "options": "temp"},
                         "properties": [{"id": "unit", "value": "celsius"}]},
                        {"matcher": {"id": "byName", "options": "hum"},
                         "properties": [{"id": "unit", "value": "humidity"},
                                        {"id": "custom.axisPlacement", "value": "right"}]}]},
    "options": {"legend": {"displayMode": "list", "placement": "bottom"},
                "tooltip": {"mode": "multi"}},
}, 0, 17, 12, 8)

add({
    "type": "state-timeline",
    "title": "Fan commands sent by the rule",
    "targets": [target(flux("actuation", ["fan"]))],
    "fieldConfig": {"defaults": {
        "mappings": [{"type": "value", "options": {
            "0": {"text": "OFF", "color": "green"},
            "1": {"text": "ON", "color": "red"}}}],
        "thresholds": thresholds([(None, "green"), (1, "red")])},
        "overrides": []},
    "options": {"mergeValues": True, "showValue": "auto", "rowHeight": 0.8},
}, 12, 17, 12, 8)

dashboard = {
    "uid": "hazeguard",
    "title": "HazeGuard Campus",
    "tags": ["hazeguard"],
    "timezone": "browser",
    "refresh": "5s",
    "time": {"from": "now-30m", "to": "now"},
    "schemaVersion": 39,
    "editable": True,
    "panels": panels,
}

out = Path(__file__).parent / "dashboards" / "hazeguard.json"
out.write_text(json.dumps(dashboard, indent=2, ensure_ascii=False) + "\n")
print(f"wrote {out} with {len(panels)} panels")
