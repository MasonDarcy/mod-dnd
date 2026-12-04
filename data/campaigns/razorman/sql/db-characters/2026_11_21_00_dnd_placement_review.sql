-- mod-dnd: the host's placement review (.dnd review, /bg3 review): each encounter group looked at, marked 'good' or
-- 'note' with what's wrong (python tools/review_notes.py lists them)
CREATE TABLE IF NOT EXISTS `dnd_placement_review` (
  `encounter_id` INT UNSIGNED NOT NULL,
  `verdict` VARCHAR(8) NOT NULL DEFAULT 'good',
  `note` VARCHAR(255) NOT NULL DEFAULT '',
  `reviewer` VARCHAR(32) NOT NULL DEFAULT '',
  `at` TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP,
  PRIMARY KEY (`encounter_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
