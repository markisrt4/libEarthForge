# SPDX-FileCopyrightText: 2026 Mark G. Russell
# SPDX-License-Identifier: MIT

import unittest
from pathlib import Path

from tools.asset_builder.builder.geofabrik import (
    load_index,
    region_map,
    resolve_region_ids,
    validate_selection,
)

FIXTURE = Path(__file__).parent / "fixtures/geofabrik-index.json"


class GeofabrikTests(unittest.TestCase):
    def setUp(self):
        self.regions = load_index(FIXTURE)
        self.mapping = region_map(self.regions)

    def test_parse_and_resolve_siblings(self):
        selected = resolve_region_ids(
            self.regions, ["europe/germany/bavaria", "europe/germany/saxony"]
        )
        self.assertEqual([x.name for x in selected], ["Bavaria", "Saxony"])

    def test_reject_parent_and_child(self):
        with self.assertRaises(ValueError):
            validate_selection(
                [
                    self.mapping["europe/germany"],
                    self.mapping["europe/germany/bavaria"],
                ],
                self.mapping,
            )

    def test_safe_id(self):
        self.assertEqual(
            self.mapping["europe/germany/bavaria"].safe_id, "europe__germany__bavaria"
        )


if __name__ == "__main__":
    unittest.main()
