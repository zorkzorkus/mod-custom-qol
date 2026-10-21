#include "Creature.h"
#include "Player.h"
#include "ScriptMgr.h"

namespace {

	constexpr uint32 QUEST_FULL_SKILL = 9000000; // Custom quest id in database

	constexpr uint16 PROFESSION_MAX_VALUE = 450; // Cap for all Grand Master professions in Wotlk

	constexpr uint16 PROFESSION_MAX_STEP = 6; // Grand Master

	constexpr uint32 ProfessionSkillIds[] = {
		171, // Alchemy
		164, // Blacksmithing
		333, // Enchanting
		202, // Engineering
		182, // Herbalism
		773, // Inscription
		755, // Jewelcrafting
		165, // Leatherworking
		186, // Mining
		393, // Skinning
		197, // Tailoring
		185, // Cooking (secondary)
		129, // First Aid (secondary)
		356, // Fishing (secondary)
	};
} // namespace

// The script name "npc_creamengine" must match creature_template.ScriptName in the database.
class npc_creamengine : public CreatureScript {
public:

	npc_creamengine() : CreatureScript("npc_creamengine") {}

	bool OnQuestReward(Player* player, Creature* /*creature*/, Quest const* quest, uint32 /*opt*/) override {
		if (quest->GetQuestId() == QUEST_FULL_SKILL) {
			for (uint32 skillId : ProfessionSkillIds) {
				if (!player->HasSkill(skillId))
					continue;

				player->SetSkill(skillId, PROFESSION_MAX_STEP, PROFESSION_MAX_VALUE, PROFESSION_MAX_VALUE);
				player->learnSkillRewardedSpells(skillId, PROFESSION_MAX_VALUE);
			}
		}
		return false;
	}
};

void AddSC_mod_custom_qol_professionskill() {
	new npc_creamengine();
}