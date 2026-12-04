-- mod-dnd: the resources list grew past 32 characters (Inspiration is its 17th value): every save was refused
ALTER TABLE `dnd_character` MODIFY `res` VARCHAR(128) NOT NULL DEFAULT '0,0,0';
