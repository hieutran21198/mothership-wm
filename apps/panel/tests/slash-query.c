// Exercise the palette's query model without a GTK window or a desktop.
#include "../slash-ui.c"

char *panelSlashCommands(void) {
	return g_strdup("Dev\tfalse\n"
		"nodes\tConnect\tnode-or-slot\tGlobal\tnodes <node>\t\t\t\n"
		"nodes connect\tConnect\tnode-or-slot\tGlobal\tnodes connect <node>\t\t2–9\t\n"
		"nodes rename\tRename a Node\tnode,name\tHome\tnodes rename <node> <name>\t\t\t1\n"
		"windows\tFind windows\twindow\tGlobal\twindows <window>\t\t\t\n"
		"windows close\tAsk a window to close\twindow?\tNode\twindows close [window]\t\tMeta + Q\t\n"
		"systems wifi scan\tScan networks\t\tHome\tsystems wifi scan\t\t\t1\n"
		"agents approve\tApprove a request\tagent\tGlobal\tagents approve <agent>\t\t\t\n"
		"agents answer\tAnswer a question\tagent,text\tGlobal\tagents answer <agent> <text>\t\t\t\n"
		"help\tHelp\tcommand?\tGlobal\thelp [command]\t\t\t\n");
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
	// The fixture is Node Dev. Its empty prompt leaves out Home-only commands.
	query("");
	g_assert_cmpuint(results->len,==,4);
	g_assert_cmpstr(row(0)->name,==,"nodes");
	g_assert_cmpstr(row(1)->name,==,"windows");
	g_assert_cmpstr(row(2)->name,==,"agents");
	// Typing still finds them, marked as returning Home.
	query("sys");
	g_assert_cmpstr(row(0)->name,==,"systems");
	g_assert_null(row(0)->command);
	query("SyStEmS wi");
	g_assert_cmpstr(row(0)->path,==,"systems wifi");
	g_assert_false(row(0)->ready);
	query("systems wifi s");
	g_assert_cmpstr(row(0)->command->description,==,"Scan networks");
	g_assert_true(row(0)->ready);
	g_assert_cmpstr(row(0)->detail,==,"Returns Home");
	query("help wifi");
	g_assert_true(showing_help);
	g_assert_cmpuint(results->len,==,1);
	g_assert_cmpstr(row(0)->name,==,"/systems wifi scan");
	g_assert_cmpstr(row(0)->detail,==,"Returns Home");
	// A command with a key shows the key, in help and in its own row.
	query("help windows close");
	g_assert_cmpstr(row(0)->detail,==,"Meta + Q");
	query("nodes co");
	g_assert_cmpstr(row(0)->path,==,"nodes connect");
	g_assert_cmpstr(row(0)->detail,==,"2–9");
}

static void node_completion(void) {
	query("nodes 2");
	g_assert_cmpstr(row(0)->name,==,"Dev");
	g_assert_cmpstr(row(0)->args[0],==,"Dev");
	g_assert_cmpstr(row(0)->detail,==,"2");
	// A number with no Node still reaches the command, which reports it; 1 is Home.
	query("nodes 1");
	g_assert_cmpuint(results->len,==,1);
	g_assert_cmpstr(row(0)->args[0],==,"1");
	query("nodes connect ");
	g_assert_cmpstr(row(0)->name,==,"Dev");
	g_assert_cmpstr(row(0)->path,==,"nodes connect");
	query("nodes connect Rev");
	g_assert_cmpstr(row(0)->path,==,"nodes connect");
	g_assert_cmpstr(row(0)->args[0],==,"Review");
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
