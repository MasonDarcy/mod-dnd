-- Razorman Christmas: every start, once the shared files have made theirs
-- everyone starts at Razorman Christmas's beginning (tools/rm_world.py START), whatever their race
UPDATE `playercreateinfo` SET `map` = 1, `zone` = 17, `position_x` = -4590.0, `position_y` = -2280.0,
  `position_z` = 90.2, `orientation` = 2.2 WHERE `class` <> 6;
