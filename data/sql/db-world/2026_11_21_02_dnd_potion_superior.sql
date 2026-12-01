-- mod-dnd: the Potion of Superior Healing (spell 2024) follows the potion rules too - a Bonus Action in combat, and
-- it can be thrown to a friend (DndSpells.cpp spell_dnd_potion)
DELETE FROM `spell_script_names` WHERE `spell_id` = 2024;
INSERT INTO `spell_script_names` (`spell_id`, `ScriptName`) VALUES (2024, 'spell_dnd_potion');
