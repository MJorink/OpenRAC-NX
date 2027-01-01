--!strict
-- Deadlocked's missions and weapons with rules of the player's own (README.md). Each hook point is
-- in the SDK's docs/reference/hooks-rac4.md; the item numbers are in catalogue/rac4/weapons.tsv.

local reward = openrac.setting("reward") :: number
local weapon_xp = openrac.setting("weapon_xp") :: number
local endless_ammo = openrac.setting("endless_ammo") :: boolean

-- What a mission pays: the mission list shows these numbers too.
openrac.hook("rac4.mission.bolt_reward", function(original, level: number, mission: number)
	return original() * reward
end)
openrac.hook("rac4.mission.points_reward", function(original, level: number, mission: number)
	return original() * reward
end)

-- The XP a weapon earns with a hit. The result says whether it is enough for its next level.
openrac.hook("rac4.weapon.add_experience", function(original, inventory: number, item: number, amount: number)
	return original(inventory, item, amount * weapon_xp)
end)

-- The ammo a shot costs. Only a mod that wants it takes the hook point.
if endless_ammo then
	openrac.hook("rac4.weapon.take_ammo", function(original, inventory: number, item: number, amount: number)
		original(inventory, item, 0)
	end)
end
