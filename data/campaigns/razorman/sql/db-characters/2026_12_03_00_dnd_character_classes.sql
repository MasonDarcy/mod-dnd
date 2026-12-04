-- mod-dnd: multiclassing - the class each level from 2 up was taken in ("=" then class ids, comma-separated; '' = a
-- character from before multiclassing: every level is the first class's)
ALTER TABLE `dnd_character` ADD COLUMN `classes` VARCHAR(64) NOT NULL DEFAULT '';
-- a subclass for each class a character has levels in ("Evocation,Life"), and the picks of several classes
ALTER TABLE `dnd_character` MODIFY `subclass` VARCHAR(64) NOT NULL DEFAULT '', MODIFY `picks` VARCHAR(512) NOT NULL DEFAULT '';
