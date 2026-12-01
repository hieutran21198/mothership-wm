// Exercise the palette's query model without a GTK window or a desktop.
#include "../slash-ui.c"

char *panelSlashCommands(void) {
	return g_strdup("Dev\tfalse\n"
		"nodes\tChoose a slot\tnode-or-slot\tGlobal\tnodes <slot>\t\n"
		"nodes connect\tConnect\tnode\tHome\tnodes connect <node>\t\n"
		"nodes rename\tRename a Node\tnode,name\tHome\tnodes rename <node> <name>\t\n"
		"windows\tFind windows\twindow\tGlobal\twindows <window>\t\n"
		"windows close\tAsk a window to close\twindow?\tNode\twindows close [window]\t\n"
		"systems wifi scan\tScan networks\t\tHome\tsystems wifi scan\t\n"
		"agents approve\tApprove a request\tagent\tGlobal\tagents approve <agent>\t\n"
		"agents answer\tAnswer a question\tagent,text\tGlobal\tagents answer <agent> <text>\t\n"
		"help\tHelp\tcommand?\tGlobal\thelp [command]\t\n");
}

char *panelSlashAgentRows(char *command) {
	if(g_str_equal(command,"agents approve"))
		return g_strdup("codex-1\tCodex · Dev · Needs approval · Run nodes connect Lab\n");
	return g_strdup("codex-1\tCodex · Dev · Working\nclaude-code-1\tClaude Code · Home · Needs input · Which database?\n");
}

const char *map_hud_shortcut(int slot) {
	return slot==2?"Dev":NULL;
}

gboolean panel_request_window_list(uint32_t serial) {
	(void)serial;
	g_assert_not_reached();
	return FALSE;
}

static struct suggestion *row(guint index) {
	g_assert_cmpuint(index,<,results->len);
	return g_ptr_array_index(results,index);
}

static void query(const char *text) {
	g_ptr_array_set_size(results,0);
	chosen=0;
	showing_help=FALSE;
	query_rows(text);
}

static void discovery(void) {
	query("");
	g_assert_cmpuint(results->len,==,5);
	g_assert_cmpstr(row(0)->name,==,"nodes");
	g_assert_cmpstr(row(2)->name,==,"systems");
	g_assert_null(row(2)->command);
	query("SyStEmS wi");
	g_assert_cmpstr(row(0)->path,==,"systems wifi");
	g_assert_false(row(0)->ready);
	query("systems wifi s");
	g_assert_cmpstr(row(0)->command->description,==,"Scan networks");
	g_assert_true(row(0)->ready);
	query("help wifi");
	g_assert_true(showing_help);
	g_assert_cmpuint(results->len,==,1);
	g_assert_cmpstr(row(0)->name,==,"/systems wifi scan");
	g_assert_cmpstr(row(0)->detail,==,"Home");
}

static void node_completion(void) {
	query("nodes 2");
	g_assert_cmpstr(row(0)->name,==,"Dev");
	g_assert_cmpstr(row(0)->args[0],==,"2");
	query("nodes Rev");
	g_assert_cmpstr(row(0)->path,==,"nodes connect");
	g_assert_cmpstr(row(0)->args[0],==,"Review");
	query("nodes rename De");
	g_assert_false(row(0)->ready);
	g_assert_cmpstr(row(0)->args[0],==,"Dev");
	query("nodes rename Dev Backend");
	g_assert_true(row(0)->ready);
	g_assert_cmpstr(row(0)->args[0],==,"Dev");
	g_assert_cmpstr(row(0)->args[1],==,"Backend");
}

// Agent rows come from the Shell service: the row names what the agent is
// doing, and its ID is the argument and the chip.
static void agent_completion(void) {
	query("agents approve ");
	g_assert_cmpuint(results->len,==,1);
	g_assert_cmpstr(row(0)->name,==,"Codex · Dev · Needs approval · Run nodes connect Lab");
	g_assert_cmpstr(row(0)->args[0],==,"codex-1");
	g_assert_cmpstr(row(0)->detail,==,"codex-1");
	g_assert_true(row(0)->ready);
	query("agents answer database");
	g_assert_cmpuint(results->len,==,1);
	g_assert_cmpstr(row(0)->args[0],==,"claude-code-1");
	g_assert_false(row(0)->ready);
	query("agents answer claude-code-1 Use SQLite");
	g_assert_cmpuint(results->len,==,1);
	g_assert_cmpstr(row(0)->args[0],==,"claude-code-1");
	g_assert_cmpstr(row(0)->args[1],==,"Use SQLite");
	g_assert_true(row(0)->ready);
}

static void window_completion(void) {
	query("windows cl");
	g_assert_cmpstr(row(0)->path,==,"windows");
	g_assert_cmpstr(row(0)->args[0],==,"42");
	g_assert_cmpstr(row(1)->args[0],==,"43");
	g_assert_cmpstr(row(2)->path,==,"windows close");
	g_assert_false(row(2)->ready);
	query("windows close cl");
	g_assert_cmpuint(results->len,==,1);
	g_assert_cmpstr(row(0)->path,==,"windows close");
	g_assert_cmpstr(row(0)->args[0],==,"42");
	query("windows close");
	g_assert_true(row(0)->ready);
	g_assert_null(row(0)->args[0]);
}

static void add_window(guint64 id,const char *node) {
	struct window_row *window=g_new0(struct window_row,1);
	*window=(struct window_row){.id=id,.title=g_strdup("Clock"),.app=g_strdup("clock"),.node=g_strdup(node)};
	g_ptr_array_add(window_rows,window);
}

int main(int argc,char **argv) {
	g_test_init(&argc,&argv,NULL);
	commands=g_ptr_array_new_with_free_func(command_free);
	results=g_ptr_array_new_with_free_func(suggestion_free);
	window_rows=g_ptr_array_new_with_free_func(window_row_free);
	node_names=g_strsplit("Dev\nReview","\n",-1);
	load_commands();
	add_window(42,"Dev");
	add_window(43,"Review");
	g_test_add_func("/slash/discovery",discovery);
	g_test_add_func("/slash/nodes",node_completion);
	g_test_add_func("/slash/windows",window_completion);
	g_test_add_func("/slash/agents",agent_completion);
	int result=g_test_run();
	g_ptr_array_unref(results);
	g_ptr_array_unref(commands);
	g_ptr_array_unref(window_rows);
	g_strfreev(node_names);
	g_free(current_scope);
	return result;
}
