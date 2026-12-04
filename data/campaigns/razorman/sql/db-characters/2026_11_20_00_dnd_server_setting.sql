-- mod-dnd: the host's settings, over the config's (.dnd party, tools/hostctl.py): 'party_size' - the party every fight
-- is tuned for (1-4)
CREATE TABLE IF NOT EXISTS `dnd_server_setting` (
  `name` VARCHAR(32) NOT NULL,
  `value` INT NOT NULL DEFAULT 0,
  PRIMARY KEY (`name`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
