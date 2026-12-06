-- the story (tools/story.py, make_story_sql.py): what carries over between encounters, server-wide
DROP TABLE IF EXISTS `dnd_story_faction`;
CREATE TABLE `dnd_story_faction` (`id` VARCHAR(16) NOT NULL, `name` VARCHAR(64) NOT NULL, `description` VARCHAR(255) NOT NULL,
  `sort` TINYINT UNSIGNED NOT NULL, PRIMARY KEY (`id`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
DROP TABLE IF EXISTS `dnd_story_thread`;
CREATE TABLE `dnd_story_thread` (`id` VARCHAR(32) NOT NULL, `title` VARCHAR(64) NOT NULL, `sort` SMALLINT UNSIGNED NOT NULL,
  PRIMARY KEY (`id`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
DROP TABLE IF EXISTS `dnd_story_entry`;
CREATE TABLE `dnd_story_entry` (`thread` VARCHAR(32) NOT NULL, `idx` TINYINT UNSIGNED NOT NULL, `cond` VARCHAR(255) NOT NULL,
  `text` VARCHAR(1000) NOT NULL, PRIMARY KEY (`thread`, `idx`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
DROP TABLE IF EXISTS `dnd_story_outcome`;
CREATE TABLE `dnd_story_outcome` (`encounter_id` INT UNSIGNED NOT NULL, `how` VARCHAR(8) NOT NULL, `effects` VARCHAR(255) NOT NULL,
  PRIMARY KEY (`encounter_id`, `how`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
DROP TABLE IF EXISTS `dnd_story_start`;
CREATE TABLE `dnd_story_start` (`encounter_id` INT UNSIGNED NOT NULL, `idx` TINYINT UNSIGNED NOT NULL, `cond` VARCHAR(255) NOT NULL,
  `node` INT UNSIGNED NOT NULL, PRIMARY KEY (`encounter_id`, `idx`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
DROP TABLE IF EXISTS `dnd_story_absent`;
CREATE TABLE `dnd_story_absent` (`encounter_id` INT UNSIGNED NOT NULL, `cond` VARCHAR(255) NOT NULL,
  PRIMARY KEY (`encounter_id`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
DROP TABLE IF EXISTS `dnd_story_world`;
CREATE TABLE `dnd_story_world` (`guid` INT UNSIGNED NOT NULL, `cond` VARCHAR(255) NOT NULL,
  PRIMARY KEY (`guid`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
DROP TABLE IF EXISTS `dnd_story_rumor`;
CREATE TABLE `dnd_story_rumor` (`id` INT UNSIGNED NOT NULL, `zone` INT UNSIGNED NOT NULL, `cond` VARCHAR(255) NOT NULL,
  `text` VARCHAR(500) NOT NULL, PRIMARY KEY (`id`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
DROP TABLE IF EXISTS `dnd_story_milestone`;
CREATE TABLE `dnd_story_milestone` (`id` VARCHAR(32) NOT NULL, `cond` VARCHAR(255) NOT NULL, `title` VARCHAR(64) NOT NULL,
  `headline` VARCHAR(255) NOT NULL, `sender` INT UNSIGNED NOT NULL, `subject` VARCHAR(64) NOT NULL, `letter` VARCHAR(1000) NOT NULL,
  `money` INT UNSIGNED NOT NULL, `item` INT UNSIGNED NOT NULL, `sort` SMALLINT UNSIGNED NOT NULL,
  PRIMARY KEY (`id`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
INSERT INTO `dnd_story_faction` (`id`, `name`, `description`, `sort`) VALUES
('razorfen', 'The Razorfen', 'Your own people, in the Downs: the elders, the pups and Thornfeast.', 0),
('horde', 'The Horde', 'The Warchief\'s people - the Crossroads, Razor Hill and Orgrimmar - and what they make of you.', 1);
INSERT INTO `dnd_story_thread` (`id`, `title`, `sort`) VALUES
('rm_thornfeast', 'Thornfeast Stolen', 0),
('rm_three_tribes', 'Three Tribes at One Fire', 1),
('rm_reindeer', 'The Great-father\'s Reindeer', 2),
('rm_letters', 'Letters for the Warchief', 3),
('rm_lanterns', 'Lanterns at the Crossroads', 4),
('rm_quilla', 'Quilla\'s Lanterns', 5),
('rm_eitrigg', 'The Warchief\'s Heart', 6);
INSERT INTO `dnd_story_entry` (`thread`, `idx`, `cond`, `text`) VALUES
('rm_thornfeast', 0, 'stage:rm_thornfeast.charge', 'The Thornfeast tree was stolen from the Downs in the night, with every present under it, and Mangletooth the carver with them. Elder Bramblewhisk asked us to find out who did it.'),
('rm_thornfeast', 1, 'stage:rm_thornfeast.charge,story:grumble_told', 'Old Grumblesnout, who was on watch, told us what he saw: iron-shod hooves in the dark, and wolves.'),
('rm_thornfeast', 2, 'stage:rm_thornfeast.trail', 'The trail led north out of the brambles. The thieves wore Kor\'kron iron, and they were bound for Camp Taurajo.'),
('rm_thornfeast', 3, 'stage:rm_thornfeast.trail,story:thrall_suspected', 'The buckle by the pit was Kor\'kron iron - the Warchief\'s own guard.'),
('rm_thornfeast', 4, 'stage:rm_thornfeast.trail,story:lookout_caught', 'The snowman on the ridge was a lookout in disguise, and we caught him.'),
('rm_thornfeast', 5, 'stage:rm_thornfeast.trail,story:thrall_named', 'A frightened Kor\'kron grunt told us whose orders they were: the Warchief\'s own.'),
('rm_thornfeast', 6, 'stage:rm_thornfeast.carver,story:cage_quiet', 'We got Mangletooth out of Camp Taurajo\'s stockade without a blow struck, and the braves never knew.'),
('rm_thornfeast', 7, 'stage:rm_thornfeast.carver,story:cage_bloody', 'We broke Mangletooth out of Camp Taurajo\'s stockade by force.'),
('rm_thornfeast', 8, 'stage:rm_thornfeast.carver,story:gate_quiet', 'We were through Taurajo\'s gate before the braves knew anyone had come.'),
('rm_thornfeast', 9, 'stage:rm_thornfeast.carver,story:escaped_quiet', 'We left Taurajo the way we came in: unseen.'),
('rm_thornfeast', 10, 'stage:rm_thornfeast.carver,story:taurajo_looks_away', 'Commander Ahanu chose not to see us go.'),
('rm_thornfeast', 11, 'stage:rm_thornfeast.decree', 'On the Gold Road the Warchief\'s tithe-men told the rest of it: Winter Veil is cancelled across the Horde, by decree, and every tree and present is to go to Orgrimmar.'),
('rm_thornfeast', 12, 'stage:rm_thornfeast.decree,story:toll_passed', 'Taxmaster Grubjaw let us through the Far Watch with a tithe-man\'s pass.'),
('rm_thornfeast', 13, 'stage:rm_thornfeast.crossroads', 'The Crossroads stood between us and Durotar.'),
('rm_thornfeast', 14, 'stage:rm_thornfeast.crossroads,story:crossroads_rallied', 'The Crossroads sang a carol under the decree, and we led it.'),
('rm_thornfeast', 15, 'stage:rm_thornfeast.crossroads,story:rider_pass', 'Mankrik gave us a rider\'s pass for the gate of Orgrimmar.'),
('rm_thornfeast', 16, 'stage:rm_thornfeast.plan', 'At the planning fire west of Razor Hill, Old Quillmother Sowtusk asked how we would go into Orgrimmar, and we told her.'),
('rm_thornfeast', 17, 'stage:rm_thornfeast.plan,story:plan_masque', 'We would go in at the gate as Winter Revelers, singing.'),
('rm_thornfeast', 18, 'stage:rm_thornfeast.plan,story:plan_sappers', 'We would go in under the Valley of Wisdom, on Kul Tiran powder.'),
('rm_thornfeast', 19, 'stage:rm_thornfeast.plan,story:plan_gift', 'We would go in as a present for the Warchief, with Kreenig\'s band in the box.'),
('rm_thornfeast', 20, 'stage:rm_thornfeast.plan,story:plan_bold', 'We would go in as we are, by the front gate.'),
('rm_thornfeast', 21, 'stage:rm_thornfeast.inside', 'We were inside the walls of Orgrimmar on the Warchief\'s cancelled Winter Veil night.'),
('rm_thornfeast', 22, 'stage:rm_thornfeast.warchief,story:thrall_redeemed', 'We gave the Warchief a carved white wolf, and he took off the Great-father\'s coat and came to the feast. Winter Veil is kept again across the Horde, and the Thornfeast tree is going home.'),
('rm_thornfeast', 23, 'stage:rm_thornfeast.warchief,story:thrall_grudging', 'We faced the Warchief down in his own hold, and he gave back the tree and the presents and would not look at us. The decree is lifted. Thornfeast is going home.'),
('rm_thornfeast', 24, 'stage:rm_thornfeast.warchief,story:thrall_beaten', 'We fought the Warchief of Winter in Grommash Hold and beat him. The decree is broken, and the Thornfeast tree is going home.'),
('rm_thornfeast', 25, 'stage:rm_thornfeast.warchief,story:tree_quiet', 'Nobody in Orgrimmar saw the tree go: we cut it loose from under the Kor\'kron\'s noses.'),
('rm_thornfeast', 26, 'stage:rm_thornfeast.warchief,story:presents_recovered', 'The pups\' presents are going home too, out of a fence\'s stall in the Drag.'),
('rm_thornfeast', 27, 'stage:rm_thornfeast.warchief,!story:presents_recovered', 'The pups\' presents were never found. Mangletooth says he\'ll carve new ones.'),
('rm_three_tribes', 0, 'stage:rm_three_tribes.one,story:razormane_allied', 'Kragtusk\'s Razormane of the Thorn Road swore their spears to Thornfeast.'),
('rm_three_tribes', 1, 'stage:rm_three_tribes.one,story:bristleback_allied', 'Seer Hoggra of the Bristleback read the mud for us, and the Bristleback are with us.'),
('rm_three_tribes', 2, 'stage:rm_three_tribes.two', 'A second tribe has come to the Razorfen\'s side.'),
('rm_three_tribes', 3, 'stage:rm_three_tribes.three', 'Razormane, Bristleback and Razorfen, and the Durotar Razormane with them: three tribes at one fire, for the first time since the Downs were young.'),
('rm_reindeer', 0, 'stage:rm_reindeer.metzen', 'We found Metzen the Reindeer lost on the Gold Road and set him free. His bells are with us now.'),
('rm_reindeer', 1, 'stage:rm_reindeer.metzen,story:metzen_hurt', 'He was hurt in the fight, and limps. He\'ll mend.'),
('rm_reindeer', 2, 'stage:rm_reindeer.helper', 'In Orgrimmar, the Great-father\'s helper Pipkin told us the Kor\'kron took the Great-father himself - and his coat.'),
('rm_reindeer', 3, 'stage:rm_reindeer.greatfather', 'The Great-father is out of his cage in the Valley of Spirits.'),
('rm_letters', 0, 'stage:rm_letters.letters', 'Matron Gruffhild of the Razor Hill orphanage gave us the orphans\' letters to Great-father Winter, to put in the Warchief\'s own hands.'),
('rm_letters', 1, 'stage:rm_letters.delivered,story:thrall_redeemed', 'The Warchief read the orphans\' letters - every one.'),
('rm_letters', 2, 'stage:rm_letters.delivered,!story:thrall_redeemed', 'We came to the Warchief\'s hold with the orphans\' letters still in our pack.'),
('rm_lanterns', 0, 'stage:rm_lanterns.saved', 'The Kor\'kron confiscators left the Crossroads with an empty cart.'),
('rm_lanterns', 1, 'stage:rm_lanterns.sung', 'The Crossroads has its lanterns, and its carol.'),
('rm_quilla', 0, 'stage:rm_quilla.promise', 'Quilla Lanternsnout made forty lanterns for the Thornfeast tree. We promised her they\'d hang on it yet.'),
('rm_quilla', 1, 'stage:rm_quilla.hung', 'The Thornfeast tree is coming home, and Quilla\'s forty lanterns will hang on it.'),
('rm_eitrigg', 0, 'stage:rm_eitrigg.asked', 'Old Karg at the bank said that if anyone knew what was wrong with the Warchief, it was Eitrigg.'),
('rm_eitrigg', 1, 'stage:rm_eitrigg.known', 'Eitrigg told us: the Warchief\'s white wolf Snowsong died at the first snow, and the next morning he cancelled Winter Veil.'),
('rm_eitrigg', 2, 'stage:rm_eitrigg.wolf', 'Mangletooth carved a white wolf for the Warchief, as alive as wood can be.');
INSERT INTO `dnd_story_outcome` (`encounter_id`, `how`, `effects`) VALUES
(301, 'peace', 'grumble_told'),
(301, 'sour', 'grumble_told'),
(301, 'fight', 'grumble_told,lean-1'),
(302, 'fight', 'sacks_saved,lean-1'),
(303, 'fight', 'lookout_caught'),
(304, 'peace', 'snoutmother_calmed'),
(304, 'fight', 'snoutmother_humbled'),
(305, 'fight', 'thokk_fought,lean-1'),
(305, 'peace', 'lean+1'),
(306, 'fight', 'razormane_broken,lean-1'),
(306, 'peace', 'rep:razorfen+1'),
(309, 'fight', 'lean-1'),
(309, 'peace', 'rep:razorfen+1'),
(312, 'fight', 'mangletooth_freed,cage_bloody,lean-1'),
(312, 'peace', 'rep:razorfen+1'),
(313, 'fight', 'manifest_read'),
(314, 'fight', 'ahanu_fought,lean-1'),
(316, 'fight', 'escaped_loud'),
(317, 'fight', 'kolkar_broken,lean-1'),
(318, 'fight', 'metzen_hurt,lean-2'),
(320, 'fight', 'decree_known'),
(321, 'fight', 'greench_slain,lean-1'),
(322, 'fight', 'herald_beaten,rep:horde-1'),
(322, 'peace', 'rep:horde+1'),
(323, 'fight', 'decorations_saved,rep:horde-1'),
(324, 'fight', 'mankrik_fought,lean-1,rep:horde-1'),
(324, 'peace', 'rep:horde+1'),
(327, 'fight', 'fireworks_spoiled'),
(328, 'fight', 'kreenig_fought,lean-1'),
(328, 'peace', 'rep:razorfen+1'),
(329, 'fight', 'garthok_fought,lean-1,rep:horde-1'),
(329, 'peace', 'rep:horde+1'),
(330, 'fight', 'reveler_costumes,lean-1'),
(331, 'fight', 'black_powder'),
(331, 'peace', 'black_powder'),
(332, 'fight', 'lean-2'),
(332, 'peace', 'rep:horde+1'),
(333, 'fight', 'blade_scattered'),
(333, 'peace', 'blade_scattered'),
(335, 'fight', 'gate_fought,lean-1,rep:horde-1'),
(336, 'fight', 'valley_feast,lean-1,rep:horde-1'),
(336, 'peace', 'rep:horde+1'),
(337, 'fight', 'presents_recovered'),
(339, 'fight', 'greatfather_with_us,lean-1'),
(340, 'fight', 'eitrigg_fought,lean-2,rep:horde-1'),
(341, 'fight', 'tree_saved'),
(342, 'peace', 'thrall_redeemed,tree_returned,rep:horde+3,rep:razorfen+2'),
(342, 'sour', 'thrall_grudging,tree_returned,rep:razorfen+1'),
(342, 'fight', 'thrall_beaten,tree_returned,rep:horde-2,rep:razorfen+2'),
(326, 'fight', 'rep:horde-1');
INSERT INTO `dnd_story_start` (`encounter_id`, `idx`, `cond`, `node`) VALUES
(335, 0, 'story:plan_masque', 33508),
(335, 1, 'story:plan_gift', 33509),
(335, 2, 'story:plan_sappers', 33510);
INSERT INTO `dnd_story_absent` (`encounter_id`, `cond`) VALUES
(315, 'story:taurajo_looks_away'),
(338, 'story:plan_sappers');
INSERT INTO `dnd_story_world` (`guid`, `cond`) VALUES
(9004001, '!resolved:339'),
(9004011, 'resolved:342,story:tree_returned,story:mangletooth_freed'),
(9004012, 'resolved:342,story:tree_returned,story:greatfather_with_us'),
(9004013, 'resolved:342,story:tree_returned,story:metzen_freed'),
(9004014, 'story:thrall_redeemed');
INSERT INTO `dnd_story_rumor` (`id`, `zone`, `cond`, `text`) VALUES
(1, 40, 'story:snoutmother_calmed', '"Old Snoutmother\'s asleep in the feast-pit with the pups on her. Somebody calmed her down without a scratch on her. Sacred sow, you know."'),
(2, 40, 'story:snoutmother_humbled', '"Somebody knocked the sacred sow flat. She\'s sulking. Nobody\'s going near her till spring."'),
(3, 0, 'story:mangletooth_taken,!story:mangletooth_freed', '"They say the Kor\'kron took a quillboar carver south to Taurajo, in chains. For carving toys, if you\'ll credit it."'),
(4, 42, 'story:mangletooth_freed', '"The quillboar carver\'s gone from the stockade - and nobody heard a thing."'),
(5, 43, 'story:metzen_freed', '"A reindeer with bells on, loose on the Gold Road! Gone north, toward Orgrimmar."'),
(6, 44, 'story:crossroads_rallied', '"Did you hear them singing at the Crossroads last night? Under the decree! Mankrik sang loudest."'),
(7, 44, 'story:decorations_saved', '"The Kor\'kron cart that came for the lanterns went home empty. Somebody \'lost\' the lot."'),
(8, 44, 'story:fireworks_spoiled', '"The Venture Co. men are crying into their beer. Their whole stock of fireworks went up in the hills at once."'),
(9, 45, 'story:durotar_razormane', '"The Razormane in the red rocks have stopped raiding. They\'re eating, for once. Somebody fed them."'),
(10, 45, 'story:letters_carried', '"The orphans\' letters to the Great-father went north. The matron gave them to a quillboar, of all things."'),
(11, 43, 'story:kolkar_sworn', '"The Koldkar at the hot spring have stopped raiding the road. Somebody gave Khan Ruuk his pride back."'),
(12, 43, 'story:greench_slain', '"The thing in the hills that stole the caravans\' presents is dead. Good riddance."'),
(13, 43, 'story:greench_friend', '"They say the big green thing in the hills gave a caravan its presents BACK. Wrapped."'),
(14, 45, 'story:blade_scattered', '"The Burning Blade\'s gone from Dustwind Cave. Somebody went in and threw them out."'),
(15, 46, 'story:presents_recovered', '"Kizzle\'s shut her stall in the Drag. Something about a quillboar and a ledger."'),
(16, 46, 'story:tree_quiet', '"The Warchief\'s tree is gone from the courtyard, and the treewarden swears he never closed his eyes."'),
(17, 46, 'story:valley_feast', '"The Valley of Strength ate the Warchief\'s feast last night. All of it."'),
(18, 46, 'story:greatfather_with_us', '"The old man in the cage in the Valley of Spirits is gone, and the frost with him."'),
(19, 0, 'story:thrall_redeemed', '"The Warchief came to the Razor Hill orphanage this morning, with a hammer full of presents. Winter Veil\'s back on!"'),
(20, 0, 'story:thrall_grudging', '"The Warchief has lifted the decree. He didn\'t say why. He hasn\'t said anything much."'),
(21, 0, 'story:thrall_beaten', '"Somebody beat the Warchief in his own hold - quillboar, they say. The decree\'s gone. Nobody knows quite what to make of it."'),
(22, 40, '!stage:rm_thornfeast.charge', '"Old Grumblesnout was on watch at the feast clearing last night. Ask him what he saw - if he\'ll say."'),
(23, 40, 'stage:rm_thornfeast.charge,!stage:rm_thornfeast.trail', '"Whoever took the tree went north. Tracks like that don\'t come from boars."'),
(24, 41, 'stage:rm_thornfeast.trail,!stage:rm_thornfeast.carver', '"The Kor\'kron took a cage into Taurajo. A big one, with somebody in it."'),
(25, 42, 'stage:rm_thornfeast.trail,!stage:rm_thornfeast.carver', '"There\'s a quillboar in the stockade cage. Carves toys for the guards\' children, they say."'),
(26, 43, 'stage:rm_thornfeast.carver,!stage:rm_thornfeast.decree', '"The Warchief\'s tithe-men sit at the Far Watch, taking a cut of every cart. Winter Veil carts most of all."'),
(27, 44, 'stage:rm_thornfeast.decree,!stage:rm_thornfeast.crossroads', '"The herald reads the decree at the board every morning. Every morning, the crowd gets quieter."'),
(28, 45, 'stage:rm_thornfeast.crossroads,!stage:rm_thornfeast.plan', '"There\'s a fire in the rocks west of here, and quillboar round it. Waiting for someone."'),
(29, 46, 'stage:rm_thornfeast.plan,!stage:rm_thornfeast.inside', '"Nobody gets past the gate tonight. Gatekeeper Durza\'s orders."'),
(30, 46, 'stage:rm_thornfeast.inside,!stage:rm_thornfeast.warchief', '"The Warchief hasn\'t left Grommash Hold in a month. They say he sits on the throne in someone else\'s coat."'),
(31, 41, '!stage:rm_three_tribes.one', '"The Razormane and the Bristleback haven\'t sat at one fire in a hundred years. Not since the Downs."'),
(32, 43, '!stage:rm_reindeer.metzen', '"Something\'s been ringing in the hills by the road at night. Bells. Like a sleigh\'s."'),
(33, 46, 'stage:rm_reindeer.helper,!stage:rm_reindeer.greatfather', '"There\'s an old man in a cage in the Valley of Spirits. Everything round him\'s frozen."'),
(34, 45, '!stage:rm_letters.letters', '"The orphans wrote letters to the Great-father. Somebody ought to deliver them."'),
(35, 44, '!stage:rm_lanterns.saved', '"The Kor\'kron are coming for the lanterns tomorrow. Every one."');
INSERT INTO `dnd_story_milestone` (`id`, `cond`, `title`, `headline`, `sender`, `subject`, `letter`, `money`, `item`, `sort`) VALUES
('mangletooth_home', 'story:mangletooth_freed', 'The Carver Is Free', 'Mangletooth of the Razorfen is out of Camp Taurajo\'s stockade.', 9100091, 'From the Stockade', 'Little one. I\'m out, and my hands still work, and I am carving you something for this, when there is time. Until then: a cookie. Don\'t laugh. It\'s what I have. - Mangletooth', 20000, 17197, 1),
('three_tribes', 'story:razormane_allied,story:bristleback_allied,story:durotar_razormane', 'Three Tribes at One Fire', 'Razormane, Bristleback and Razorfen sit together for Thornfeast.', 9100051, 'Spears for Thornfeast', 'Kragtusk says we all owe you a tusk. Hoggra says the earth owes you something too. I say: here\'s some meat and some coin, and don\'t let it go to your head. - Kreenig', 30000, 21235, 2),
('crossroads_cheer', 'story:crossroads_rallied,story:decorations_saved', 'The Crossroads Sing', 'The Crossroads have kept their lanterns, decree or no decree.', 9100039, 'Lanterns Lit', 'Lanterns on every post and the whole town singing - first Winter Veil since she\'s been gone that I\'ve felt like singing. Drink this. On me. - Mankrik', 30000, 17198, 3),
('thornfeast_restored', 'story:tree_returned', 'Thornfeast Comes Home', 'The Razorfen\'s tree is home in the Downs, and Thornfeast is kept.', 9100092, 'A Tree in the Downs', 'It\'s a fine tree. Thorny. Excellent. I\'ve hung a bell on it - you\'ll know the one. Merry Winter Veil, and a merry Thornfeast. - Great-father Winter', 50000, 21254, 4),
('warchief_redeemed', 'story:thrall_redeemed', 'Winter Veil Is Back', 'The Warchief has lifted his decree: Winter Veil is kept across the Horde.', 9100094, 'From Grommash Hold', 'I\'ve a wolf on my table now, carved in white pine, and every time I look at it I remember who brought it. The Horde owes the Razorfen a Winter Veil. So do I. Lok\'tar - and merry Winter Veil. - Thrall', 80000, 21254, 5);
DROP TABLE IF EXISTS `dnd_story_stage`;
CREATE TABLE `dnd_story_stage` (`id` VARCHAR(64) NOT NULL, `sort` SMALLINT UNSIGNED NOT NULL, `quest` VARCHAR(64) NOT NULL,
  `cond` VARCHAR(500) NOT NULL, `effects` VARCHAR(255) NOT NULL, `xp` INT UNSIGNED NOT NULL, `items` VARCHAR(128) NOT NULL,
  `zone` INT UNSIGNED NOT NULL, PRIMARY KEY (`id`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
DROP TABLE IF EXISTS `dnd_story_place`;
CREATE TABLE `dnd_story_place` (`id` VARCHAR(32) NOT NULL, `cond` VARCHAR(255) NOT NULL, `text` VARCHAR(255) NOT NULL,
  `map` INT UNSIGNED NOT NULL, `x` FLOAT NOT NULL, `y` FLOAT NOT NULL, `z` FLOAT NOT NULL, `radius` FLOAT NOT NULL,
  PRIMARY KEY (`id`)) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
INSERT INTO `dnd_story_stage` (`id`, `sort`, `quest`, `cond`, `effects`, `xp`, `items`, `zone`) VALUES
('rm_thornfeast.charge', 1, 'Thornfeast Stolen', 'count:story:q_elder_charge|story:mangletooth_taken>=1', '', 0, '', 40),
('rm_thornfeast.trail', 2, 'Thornfeast Stolen', 'stage:rm_thornfeast.charge,story:taurajo_known', '', 0, '118:1', 40),
('rm_thornfeast.carver', 3, 'Thornfeast Stolen', 'stage:rm_thornfeast.trail,story:mangletooth_freed', '', 0, '118:2', 42),
('rm_thornfeast.decree', 4, 'Thornfeast Stolen', 'stage:rm_thornfeast.carver,count:story:decree_known|resolved:320>=1', '', 0, '', 43),
('rm_thornfeast.crossroads', 5, 'Thornfeast Stolen', 'stage:rm_thornfeast.decree,count:story:crossroads_rallied|story:rider_pass|story:wind_riders_free|resolved:324>=1', '', 0, '858:1', 44),
('rm_thornfeast.plan', 6, 'Thornfeast Stolen', 'stage:rm_thornfeast.crossroads,count:story:plan_masque|story:plan_sappers|story:plan_gift|story:plan_bold>=1', '', 0, '858:2', 45),
('rm_thornfeast.inside', 7, 'Thornfeast Stolen', 'stage:rm_thornfeast.plan,resolved:335', '', 0, '', 46),
('rm_thornfeast.warchief', 8, 'Thornfeast Stolen', 'stage:rm_thornfeast.inside,resolved:342', '', 0, '1710:2', 46),
('rm_three_tribes.one', 9, 'Three Tribes at One Fire', 'count:story:razormane_allied|story:bristleback_allied|story:durotar_razormane>=1', '', 0, '', 41),
('rm_three_tribes.two', 10, 'Three Tribes at One Fire', 'stage:rm_three_tribes.one,count:story:razormane_allied|story:bristleback_allied|story:durotar_razormane>=2', '', 0, '118:2', 41),
('rm_three_tribes.three', 11, 'Three Tribes at One Fire', 'stage:rm_three_tribes.two,story:razormane_allied,story:bristleback_allied,story:durotar_razormane', '', 0, '858:2', 45),
('rm_reindeer.metzen', 12, 'The Great-father\'s Reindeer', 'story:metzen_freed', '', 0, '17198:2', 43),
('rm_reindeer.helper', 13, 'The Great-father\'s Reindeer', 'stage:rm_reindeer.metzen,story:q_pipkin_asked', '', 0, '', 46),
('rm_reindeer.greatfather', 14, 'The Great-father\'s Reindeer', 'stage:rm_reindeer.helper,story:greatfather_with_us', '', 0, '21254:3', 46),
('rm_letters.letters', 15, 'Letters for the Warchief', 'story:letters_carried', '', 0, '', 45),
('rm_letters.delivered', 16, 'Letters for the Warchief', 'stage:rm_letters.letters,resolved:342', '', 0, '', 46),
('rm_lanterns.saved', 17, 'Lanterns at the Crossroads', 'story:decorations_saved', '', 0, '', 44),
('rm_lanterns.sung', 18, 'Lanterns at the Crossroads', 'stage:rm_lanterns.saved,story:crossroads_rallied', '', 0, '17197:3', 44),
('rm_quilla.promise', 19, 'Quilla\'s Lanterns', 'story:q_quilla_promise', '', 0, '', 40),
('rm_quilla.hung', 20, 'Quilla\'s Lanterns', 'stage:rm_quilla.promise,story:tree_returned', '', 0, '21254:2', 46),
('rm_eitrigg.asked', 21, 'The Warchief\'s Heart', 'count:story:q_karg_eitrigg|story:thrall_heart_known>=1', '', 0, '', 46),
('rm_eitrigg.known', 22, 'The Warchief\'s Heart', 'stage:rm_eitrigg.asked,story:thrall_heart_known', '', 0, '', 46),
('rm_eitrigg.wolf', 23, 'The Warchief\'s Heart', 'stage:rm_eitrigg.known,story:new_wolf', '', 0, '1710:1', 46);
DELETE FROM `creature_template` WHERE `entry` BETWEEN 9100160 AND 9100189;
DELETE FROM `creature_template_model` WHERE `CreatureID` BETWEEN 9100160 AND 9100189;
DELETE FROM `creature_template_addon` WHERE `entry` BETWEEN 9100160 AND 9100189;
DELETE FROM `creature` WHERE `guid` BETWEEN 9004001 AND 9004099;
INSERT INTO `creature` (`guid`, `id`, `map`, `spawnMask`, `phaseMask`, `equipment_id`, `position_x`, `position_y`, `position_z`, `orientation`, `spawntimesecs`, `wander_distance`, `currentwaypoint`, `MovementType`) VALUES
(9004001, 9100092, 1, 1, 1, 0, 1875.0, -4712.0, 40.1, 0.6, 300, 0, 0, 0),
(9004011, 9100091, 1, 1, 1, 0, -4585.0, -2277.0, 90.2, 3.8, 300, 0, 0, 0),
(9004012, 9100092, 1, 1, 1, 0, -4594.0, -2275.5, 90.2, 5.2, 300, 0, 0, 0),
(9004013, 9100093, 1, 1, 1, 0, -4597.0, -2279.0, 90.2, 0.1, 300, 0, 0, 0),
(9004014, 9100094, 1, 1, 1, 0, -4589.0, -2273.0, 90.2, 4.6, 300, 0, 0, 0);
