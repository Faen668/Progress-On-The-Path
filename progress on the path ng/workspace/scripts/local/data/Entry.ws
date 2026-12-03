//---------------------------------------------------
//-- Tracked Entry ----------------------------------
//---------------------------------------------------

class CPotP_Entry
{
	var uuid			: string;
	var identifier		: string;
	var title			: string;
	var category		: PotP_Preview_Array_Type;
	var entry_type		: PotP_Preview_Entry_Type;
	var region			: PotP_Preview_Region;
	var filter			: int;
	var sub_filter		: int;
	var status			: EPotP_Status;

	var is_missable		: bool;
	var is_modadded		: bool;
	var is_note			: bool;		// a Library note, not a book: listed and marked read, never counted in progress
	var is_journal		: bool;		// a note bound as a book is: a journal, a diary, a log
	var shelf			: int;		// a Library entry's shelf, from 0 (PotP_LibraryShelf's numbers)
	var untracked		: bool;		// its kind is turned off in Tracked Contents: listed, but not counted, announced or pinned
	var dlc_index		: int;

	var missable_group	: CPotP_Section;
	var missable_tip	: string;

	var entry_name		: string;
	var alt_entry_name	: string;	// a quest's journal name in another version of its mod

	var map_region		: string;
	var position		: Vector;
	var starts_unlocked	: bool;

	var from_hour		: int;
	var to_hour			: int;

	var fallback_facts	: array<string>;
	var fallback_journal	: name;
	// An event's Brothers In Arms facts, read once per save by PotP_ImportEventRecord, for events played before PotP heard
	// them. After that only PotP's own facts count, so BIA being there or not changes nothing.
	var import_involved	: array<string>;	// he got involved: done
	var import_ignored	: array<string>;	// he walked by, or it can't happen any more: missed
	var import_over		: array<string>;	// it ended, either way: done unless an ignored one says otherwise
	var lore_title		: int;		// an event's journal title in Brothers In Arms' Events, whose journal tells its story
	var lore_outcomes	: array<int>;	// the BIA string ids of what can come of an event, in the order they're told
	var lore_done		: int;			// what came of it once it's done, when no quest block tells it apart
	var opened_radius	: float;		// begun once he's this close to its pin, in its hours, where no quest block tells

	var missed_fact		: string;
	var missed_unless	: string;		// not missed after all if this fact is set
	var also_missed_fact	: string;	// missed if this is set, whatever else
	var more_missed_after	: array<string>;	// more ways to be missed: each fact, unless its partner in more_missed_unless is set
	var more_missed_unless	: array<string>;
	var outcome_facts	: array<string>;	// a journal quest that completes either way: only one of these makes it done
	var unlock_facts	: array<string>;	// an event that opens when all of these are set

	var pin_name		: name;
	var alt_pin_name	: name;		// the same pin under another name, such as before or after a mod renames it

	var item_name		: name;
	var variations		: array<name>;
	var upgrade_group	: string;	// a piece of witcher gear: its tiers share this, and the overlay shows them as one row
	var upgrade_tier	: int;		// from 0, the plain piece
	var upgrade_tiers	: int;		// how many tiers the piece has
	var upgrade_above	: CPotP_Entry;	// the same piece's next tier, crafted from this one, and the one it's crafted from
	var upgrade_below	: CPotP_Entry;
	var card_names		: array<name>;
	var card_type		: PotP_Preview_CardType;

	var creature_name_id	: int;		// tells a bestiary entry apart: the game's name for it
	var creature_alt_ids	: array<int>;	// the same creature's other entries, by their names (a DLC's own), found as it
	var creature_image		: string;
	var creature_template	: string;	// its model, for the Live Bestiary: an npc template's path, with / between folders
	var creature_items		: array<name>;
	var creature_texts		: array<int>;

	//---------------------------------------------------

	public function Init(entry_uuid: string, entry_category: PotP_Preview_Array_Type, type_value: PotP_Preview_Entry_Type, entry_region: PotP_Preview_Region, filter_value: int, sub_filter_value: int) : CPotP_Entry
	{
		var type_int : int = (int)type_value;

		uuid		= entry_uuid;
		category	= entry_category;
		entry_type	= type_value;
		region		= entry_region;
		filter		= filter_value;
		sub_filter	= sub_filter_value;
		status		= PotP_S_Available;

		dlc_index	= type_int % 3;
		is_missable	= (type_int / 3) == 1;
		is_modadded	= (type_int / 3) == 2;
		return this;
	}

	//---------------------------------------------------

	public function SetItem(base_item: name) : CPotP_Entry
	{
		item_name = base_item;
		variations.Clear();
		variations.PushBack(base_item);
		return this;
	}

	//---------------------------------------------------

	public function SetUpgrade(group: string, tier: int, count: int) : CPotP_Entry
	{
		upgrade_group = group;
		upgrade_tier = tier;
		upgrade_tiers = count;
		return this;
	}

	//---------------------------------------------------

	public function AddVariation(variation: name)
	{
		if (variation != '' && !variations.Contains(variation))
		{
			variations.PushBack(variation);
		}
	}

	//---------------------------------------------------

	public function AddCardVariation(variation: name, card_name: name)
	{
		variations.PushBack(variation);
		card_names.PushBack(card_name);
	}

	//---------------------------------------------------

	public function AddFallbackFact(fact_name: string)
	{
		if (fact_name != "" && !fallback_facts.Contains(fact_name))
		{
			fallback_facts.PushBack(fact_name);
		}
	}

	//---------------------------------------------------

	// kind: 1 involved, 2 ignored, 3 over (see import_involved)
	public function AddImportFact(kind: int, fact_name: string)
	{
		if (fact_name == "")
		{
			return;
		}
		switch (kind)
		{
		case 1:
			import_involved.PushBack(fact_name);
			break;
		case 2:
			import_ignored.PushBack(fact_name);
			break;
		default:
			import_over.PushBack(fact_name);
			break;
		}
	}

	//---------------------------------------------------

	public function IsDone() : bool
	{
		return status == PotP_S_Completed || status == PotP_S_Ignored;
	}

	//---------------------------------------------------
}
