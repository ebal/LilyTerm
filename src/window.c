/*
 * Copyright (c) 2008-2014 Lu, Chao-Ming (Tetralet).  All rights reserved.
 *
 * This file is part of LilyTerm.
 *
 * LilyTerm is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * LilyTerm is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with LilyTerm.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "window.h"
#ifdef __APPLE__
#  include <objc/runtime.h>
#  include <objc/message.h>
#  include <libproc.h>
#endif

extern gboolean proc_exist;

extern GList *window_list;
gboolean checked_profile_version = FALSE;
extern gboolean single_process;
GtkWidget *active_window = NULL;
GtkWidget *last_active_window = NULL;
GtkWidget *menu_active_window = NULL;

gboolean exceed_PID_MAX_DEFAULT = FALSE;
struct Process_Data *process_data = NULL;
extern struct Error_Data error_data;

extern gboolean force_to_quit;
extern gint dialog_activated;
extern gboolean menu_activated;

gboolean safe_mode = FALSE;
extern gboolean confirm_to_execute;

// user_environ should be separated with <tab>
// win_data_orig and page_data_orig are used when dragging a vte to root window.
GtkNotebook *new_window(int argc,
			char *argv[],
			gchar *shell,
			gchar *environment,
			gchar *locale_list,
			gchar *PWD,
			gchar *HOME,
			const gchar *VTE_CJK_WIDTH_STR,
			gboolean VTE_CJK_WIDTH_STR_overwrite_profile,
			const gchar *wmclass_name,
			gchar *wmclass_class,
			gchar *user_environ,
			gchar *encoding,
			gboolean encoding_overwrite_profile,
			gchar *lc_messages,
			struct Window *win_data_orig,
			struct Page *page_data_orig)
{
#ifdef DETAIL
	g_debug("! Launch new_window() with argc = %d, VTE_CJK_WIDTH_STR = %s, "
		"user_environ = %s, encoding = %s, win_data_orig = %p, page_data_orig = %p",
		argc, VTE_CJK_WIDTH_STR, user_environ, encoding, win_data_orig, page_data_orig);
	print_array("! Launch new_window() with argv", argv);
#endif
	struct Window *win_data = g_new0(struct Window, 1);
#ifdef SAFEMODE
	if (win_data==NULL) return NULL;
#endif
	window_list = g_list_append (window_list, win_data);

// ---- create main window ---- //

	win_data->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
	gtk_window_set_title(GTK_WINDOW(win_data->window), PACKAGE);
	set_window_icon(win_data->window);

	// save the data first
	g_object_set_data(G_OBJECT(win_data->window), "Win_Data", win_data);

	win_data->home = g_strdup(HOME);
	win_data->init_dir = get_init_dir(-1, NULL, PWD, HOME);
#ifdef SAFEMODE
	if (win_data->init_dir)
	{
#endif
		if (g_chdir(win_data->init_dir))
		{
			g_free(win_data->init_dir);
			win_data->init_dir = NULL;
		}
#ifdef SAFEMODE
	}
#endif

	if (shell && shell[0]!='\0')
		win_data->shell = g_strdup(shell);
	else
	{
		struct passwd *user_data = getpwuid(getuid());
		if (user_data) win_data->shell = g_strdup(user_data->pw_shell);
	}
	if ((win_data->shell==NULL) || (win_data->shell[0]=='\0'))
	{
		g_free(win_data->shell);
		win_data->shell = g_strdup("/bin/sh");
	}

	if ((wmclass_name == NULL) || (wmclass_name[0]=='\0')) wmclass_name = BINARY;
	if ((wmclass_class == NULL) || (wmclass_class[0]=='\0')) wmclass_class = PACKAGE;
	win_data->wmclass_name = g_strdup(wmclass_name);
	win_data->wmclass_class = g_strdup(wmclass_class);
#ifdef SAFEMODE
	if ((wmclass_class) && (wmclass_class[0]>='a') && (wmclass_class[0]<='z'))
#else
	if ((wmclass_class[0]>='a') && (wmclass_class[0]<='z'))
#endif
		win_data->wmclass_class[0] += ('A' - 'a');
	// Deprecated since gtk+ 3.22, but still the only way to honor --name/--class
	// on X11. It does nothing on Wayland, where the app_id is the program name.
#ifdef G_GNUC_BEGIN_IGNORE_DEPRECATIONS
	G_GNUC_BEGIN_IGNORE_DEPRECATIONS
#endif
	gtk_window_set_wmclass(GTK_WINDOW(win_data->window), win_data->wmclass_name, win_data->wmclass_class);
#ifdef G_GNUC_END_IGNORE_DEPRECATIONS
	G_GNUC_END_IGNORE_DEPRECATIONS
#endif

	win_data->runtime_locale_list = g_strdup(locale_list);
	win_data->runtime_encoding = g_strdup(encoding);
	win_data->runtime_LC_MESSAGES = g_strdup(lc_messages);

	win_data->environment = g_strdup(environment);

// ---- environ, command line option and user settings---- //

	if (win_data_orig==NULL)
	{
		if (! window_option(win_data, encoding, argc, argv))
		{
			// Don't execute the command!
			window_list = g_list_remove (window_list, win_data);
			destroy_window(win_data);
#ifdef SAFEMODE
			win_data = NULL;
#endif
			return NULL;
		}
		if ((last_active_window) &&
		    (((win_data->argc) && (win_data->execute_command_in_new_tab)) || win_data->join_as_new_tab) &&
		    win_data->join_as_new_tab != -1)
		{
			gint i, init_tab_number = win_data->init_tab_number;
			struct Window *active_win_data = (struct Window *)g_object_get_data(G_OBJECT(last_active_window), "Win_Data");
#ifdef SAFEMODE
			// Treat it as win_data->execute_command_in_new_tab = FALSE
			if (active_win_data!=NULL)
			{
#endif
				struct Page *page_data = get_page_data_from_vte(active_win_data->current_vte, active_win_data, -1);
#ifdef SAFEMODE
				if (page_data!=NULL)
				{
#endif
					active_win_data->command = win_data->command;
					active_win_data->argv = win_data->argv;
					active_win_data->argc = win_data->argc;
					active_win_data->hold = win_data->hold;

					if (win_data->custom_tab_names_str)
					{
						if (active_win_data->custom_tab_names_str)
						{
							g_string_append_printf(active_win_data->custom_tab_names_str, "%c%s", SEPARATE_CHAR,
									       win_data->custom_tab_names_str->str);
							g_strfreev(active_win_data->custom_tab_names_strs);
						}
						else
							active_win_data->custom_tab_names_str = g_string_new(win_data->custom_tab_names_str->str);

						active_win_data->custom_tab_names_strs = split_string(active_win_data->custom_tab_names_str->str, SEPARATE_STR, -1);
						active_win_data->custom_tab_names_total = count_char_in_string(active_win_data->custom_tab_names_str->str, SEPARATE_CHAR) + 1;
						// g_debug("(%p): Got win_data->custom_tab_names_str = %s win_data->custom_tab_names_total = %d "
						//	"win_data->custom_tab_names_current = %d",
						//	active_win_data, active_win_data->custom_tab_names_str->str,
					}

					gchar *FINAL_encoding = encoding;
					if ( (! encoding_overwrite_profile) &&
					     win_data->default_encoding &&
					     win_data->default_encoding[0]!='\0')
						FINAL_encoding = win_data->default_encoding;

					const gchar *FINAL_VTE_CJK_WIDTH = VTE_CJK_WIDTH_STR;
					if ( (! VTE_CJK_WIDTH_STR_overwrite_profile) &&
					     win_data->VTE_CJK_WIDTH_STR &&
					     win_data->VTE_CJK_WIDTH_STR[0] != '\0')
						FINAL_VTE_CJK_WIDTH = win_data->VTE_CJK_WIDTH_STR;
					for (i=0; i<init_tab_number; i++)
					{
						gint current_page_no = gtk_notebook_get_current_page(GTK_NOTEBOOK(active_win_data->notebook));

						// struct Page *add_page(struct Window *win_data,
						//			 struct Page *page_data_prev,
						//			 GtkWidget *menuitem_encoding,
						//			 gchar *encoding,
						//			 gchar *runtime_locale_encoding,
						//			 gchar *locale,
						//			 gchar *environments,
						//			 gchar *user_environ,
						//			 gchar *VTE_CJK_WIDTH_STR,
						//			 gboolean add_to_next)

						if ( ! add_page(active_win_data,
								page_data,
								NULL,
								FINAL_encoding,
								encoding,
								win_data->default_locale,
								environment,
								user_environ,
								FINAL_VTE_CJK_WIDTH,
								FALSE))
							gtk_notebook_set_current_page(GTK_NOTEBOOK(active_win_data->notebook),
										      current_page_no);
					}
					window_list = g_list_remove (window_list, win_data);
					destroy_window(win_data);
#ifdef SAFEMODE
					win_data=NULL;
#endif
					return NULL;
#ifdef SAFEMODE
				}
			}
#endif
		}
		get_user_settings(win_data, encoding);
	}
	else
	{
		win_data_dup(win_data_orig, win_data);
		// the init_rgba() must run before the window is mapped!
		if (win_data->use_rgba == -1) init_rgba(win_data);
	}

	if (VTE_CJK_WIDTH_STR && VTE_CJK_WIDTH_STR[0] != '\0')
	{
		g_free(win_data->VTE_CJK_WIDTH_STR);
		win_data->VTE_CJK_WIDTH_STR = g_strdup(VTE_CJK_WIDTH_STR);
	}

// ---- the events of window---- //

	// close application if [Close Button] clicked
	g_signal_connect(G_OBJECT(win_data->window), "delete_event",
			 G_CALLBACK(window_quit), win_data);
	// if function key pressed
	g_signal_connect(G_OBJECT(win_data->window), "key-press-event",
			 G_CALLBACK(window_key_press), win_data);
	g_signal_connect(G_OBJECT(win_data->window), "key-release-event",
			 G_CALLBACK(window_key_release), win_data);
	// if get focus, the size of vte is NOT resizeable.
	g_signal_connect_after(G_OBJECT(win_data->window), "focus-in-event",
			       G_CALLBACK(window_get_focus), win_data);
	// if lost focus, the size of vte is resizeable.
	g_signal_connect(G_OBJECT(win_data->window), "focus-out-event",
			 G_CALLBACK(window_lost_focus), win_data);
	// if the theme/fonts changed
	g_signal_connect_after(G_OBJECT(win_data->window), "style-set",
			       G_CALLBACK(window_style_set), win_data);
	g_signal_connect(G_OBJECT(win_data->window), "size-allocate",
			 G_CALLBACK(window_size_allocate), win_data);

// ---- create notebook ---- //

	win_data->notebook = gtk_notebook_new();
	set_widget_thickness(win_data->notebook, 0);

	gtk_notebook_set_scrollable(GTK_NOTEBOOK(win_data->notebook), TRUE);
	hide_and_show_tabs_bar(win_data , win_data->show_tabs_bar);

	gtk_notebook_set_show_border(GTK_NOTEBOOK(win_data->notebook), FALSE);
	// We used markup on tab names, so that we can't use popup on the notebook.
	// Enable drag and drog
	gtk_notebook_set_group_name (GTK_NOTEBOOK(win_data->notebook), PACKAGE);
	g_signal_connect(G_OBJECT(win_data->notebook), "page-added",
			 G_CALLBACK(notebook_page_added), win_data);
	if (win_data->tabs_bar_position)
		gtk_notebook_set_tab_pos(GTK_NOTEBOOK(win_data->notebook), GTK_POS_BOTTOM);
	gtk_container_add(GTK_CONTAINER(win_data->window), search_overlay_new(win_data));
	g_signal_connect(G_OBJECT(win_data->notebook), "page-reordered", G_CALLBACK(reorder_page_number), win_data->window);
	g_signal_connect(G_OBJECT(win_data->notebook), "create-window", G_CALLBACK(create_window), win_data);
#ifdef GEOMETRY
	g_signal_connect(G_OBJECT(win_data->notebook), "size-allocate", G_CALLBACK(widget_size_allocate), "notebook");
#endif

// ---- add a new page---- //

	gchar *FINAL_encoding = encoding;
	if ( (! encoding_overwrite_profile) &&
	     win_data->default_encoding &&
	     win_data->default_encoding[0]!='\0')
		FINAL_encoding = win_data->default_encoding;

	const gchar *FINAL_VTE_CJK_WIDTH = VTE_CJK_WIDTH_STR;
	if ( (! VTE_CJK_WIDTH_STR_overwrite_profile) &&
	     win_data->VTE_CJK_WIDTH_STR &&
	     win_data->VTE_CJK_WIDTH_STR[0] != '\0')
		FINAL_VTE_CJK_WIDTH = win_data->VTE_CJK_WIDTH_STR;

	// add a new page to notebook. run_once=TRUE.
	if (page_data_orig==NULL)
	{
		// FIXME: Will it different if win_data_orig==NULL or not?
		gint i;
		for (i=0; i<win_data->init_tab_number; i++)
		{

			// add_page(struct Window *win_data,
			//	    struct Page *page_data_prev,
			//	    GtkWidget *menuitem_encoding,
			//	    gchar *encoding,
			//	    gchar *locale,
			//	    gchar *environments,
			//	    gchar *user_environ,
			//	    gchar *VTE_CJK_WIDTH_STR,
			//	    gboolean add_to_next)
			if ( ! add_page(win_data,
					NULL,
					NULL,
					FINAL_encoding,
					encoding,
					win_data->default_locale,
					NULL,
					user_environ,
					FINAL_VTE_CJK_WIDTH,
					win_data->new_tab_next_to_current))
				return NULL;
		}
	}
	else
	{
		// It is for the new window which dragged the vte tab to the root window
#ifdef SAFEMODE
		if ((win_data != NULL) && (win_data_orig != NULL))
		{
#endif
			win_data->current_vte = win_data_orig->current_vte;
			win_data->hints_type = HINTS_SKIP_ONCE;
#  ifdef GEOMETRY
			fprintf(stderr, "\033[1;%dm!! new_window(win_data %p): set win_data->hints_type = %d !!\033[0m\n",
				ANSI_COLOR_BLUE, win_data, win_data->hints_type);
#  endif
			resize_to_exist_widget(win_data);
#ifdef SAFEMODE
		}
#endif
	}

// ---- finish! ---- //

	// Due to the bug(?) in GTK3+, window must shown before gtk_window_parse_geometry()
	//	    the window should be set up before gtk_window_parse_geometry() is called.
	gtk_widget_show_all(win_data->window);

	if (win_data_orig==NULL)
	{
		if (win_data->geometry && (win_data->geometry[0]!='\0'))
		{
#ifdef GEOMETRY
			g_debug("@ new_window(for %p): Trying to set the geometry to %s...",
				win_data->window, win_data->geometry);
#endif
			// Wayland clients can not place their own toplevels: there
			// gtk_window_move() is a no-op, and only the size is honored.
			gint offset_x = 0, offset_y = 0;
			gint mask = parse_geometry_str(win_data->geometry, &offset_x, &offset_y, NULL, NULL);
			if ((mask & GEOMETRY_HAS_X) && (mask & GEOMETRY_HAS_Y) &&
			    (! (mask & (GEOMETRY_X_NEGATIVE | GEOMETRY_Y_NEGATIVE))))
				gtk_window_move (GTK_WINDOW(win_data->window), offset_x, offset_y);
		}
	}

	// FIXME: I don't think we should call window_resizable() over and over.

	// input method menu can't not be shown before window is shown.
	if (create_menu(win_data) == FALSE) return NULL;

	//	// fix the color data after menu had been created.

	// fullscreen!
	if (win_data->window_status==WINDOW_START_WITH_FULL_SCREEN)
	{
#ifdef GEOMETRY
		fprintf(stderr, "\033[1;%dm!! new_window(%p): calling deal_key_press(KEY_FULL_SCREEN)!!\033[0m\n",
			ANSI_COLOR_WHITE, win_data->window);
#endif
		GtkWidget *menu_active_windows_orig = menu_active_window;
		menu_active_window = win_data->window;
		deal_key_press(win_data->window, KEY_FULL_SCREEN, win_data);
		menu_active_window = menu_active_windows_orig;
	}
	return GTK_NOTEBOOK(win_data->notebook);
}

// The directory to start in: PWD, else the one of process PID, else the one
// the shell in VTE reported (OSC 7), else HOME.
gchar *get_init_dir(pid_t pid, GtkWidget *vte, gchar *pwd, gchar *home)
{
#ifdef DETAIL
	g_debug("! Launch get_init_dir() with pwd = %s, home = %s", pwd, home);
#endif
	if (pwd && (g_file_test(pwd, G_FILE_TEST_EXISTS))) return g_strdup(pwd);
	if (pid>0)
	{
		gchar *dir = get_tab_name_with_current_dir(pid);
#ifdef SAFEMODE
		if (dir && (g_file_test(dir, G_FILE_TEST_IS_DIR))) return dir;
#else
		if (g_file_test(dir, G_FILE_TEST_IS_DIR)) return dir;
#endif
		g_free(dir);
	}
	// A root shell (sudo -s), or one whose directory is gone: /proc (or
	// libproc on macOS) does not tell. The shell may have said it.
	if (vte)
	{
		gchar *dir = get_vte_reported_dir(vte);
		if (dir && (g_file_test(dir, G_FILE_TEST_IS_DIR))) return dir;
		g_free(dir);
	}
	if (home && (g_file_test(home, G_FILE_TEST_EXISTS))) return g_strdup(home);
	gchar *dir = g_get_current_dir();
#ifdef SAFEMODE
	if (dir && (g_file_test(dir, G_FILE_TEST_EXISTS))) return dir;
#else
	if (g_file_test(dir, G_FILE_TEST_EXISTS)) return dir;
#endif
	return g_strdup("/");
}

void set_window_icon(GtkWidget *window)
{
#ifdef DETAIL
	g_debug("! Launch set_window_icon() on window = %p", window);
#endif
#ifdef SAFEMODE
	if (window==NULL) return;
#endif
	GdkPixbuf *icon = gdk_pixbuf_new_from_file(ICON_PATH, NULL);
	if (icon)
	{
		gtk_window_set_icon(GTK_WINDOW(window), icon);
		g_object_unref(icon);
	}
	else
		// not installed in ICONDIR (e.g. the static build in ~/.local):
		// the icon theme may have it, as installed by install.sh
		gtk_window_set_icon_name(GTK_WINDOW(window), BINARY);
}

#ifdef __APPLE__
// The four char codes of the Apple event the Dock sends for [Quit]
#  define MACOS_EVENT_CLASS_CORE 0x61657674	// 'aevt'
#  define MACOS_EVENT_ID_QUIT 0x71756974	// 'quit'

// the same as [Quit] on the right click menu: it asks first if programs run in the tabs
static gboolean macos_quit(gpointer data)
{
	struct Window *win_data = NULL;
	if (active_window) win_data = (struct Window *)g_object_get_data(G_OBJECT(active_window), "Win_Data");
	if ((win_data==NULL) && window_list) win_data = window_list->data;
	if (win_data)
		main_quit(NULL, win_data);
	else
		quit_gtk();
	return FALSE;
}

// The handler of the quit Apple event. A dialog may show up: run it from the main loop.
static void macos_quit_event(id self, SEL cmd, id event, id reply)
{
	g_idle_add(macos_quit, NULL);
}

// [NSApp hide:nil] and the like
static void macos_app_send(const gchar *selector)
{
	id app = ((id (*)(Class, SEL))objc_msgSend)(objc_getClass("NSApplication"), sel_registerName("sharedApplication"));
	((void (*)(id, SEL, id))objc_msgSend)(app, sel_registerName(selector), (id)NULL);
}

// The Cmd keys of every macOS application, for the ones no key binding took:
// Cmd Q quits, Cmd H hides LilyTerm, Cmd+Alt H the other applications, Cmd M
// minimizes the window. It always takes the key.
static gboolean macos_command_key(GtkWidget *window, gint keyval, guint state)
{
	guint mods = state & (GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK | COMMAND_MASK);
	if (mods == COMMAND_MASK)
	{
		switch (keyval)
		{
			case GDK_KEY_Q:
				g_idle_add(macos_quit, NULL);
				break;
			case GDK_KEY_H:
				macos_app_send("hide:");
				break;
			case GDK_KEY_M:
				gtk_window_iconify(GTK_WINDOW(window));
				break;
		}
	}
	else if ((mods == (COMMAND_MASK | GDK_MOD1_MASK)) && (keyval == GDK_KEY_H))
		macos_app_send("hideOtherApplications:");
	return TRUE;
}

// ---- The menu bar of macOS ----
//
// GTK+ 3 shows none for an application without GtkApplication. Its items do
// what the key bindings do (deal_key_press()); they show the key of the
// binding, but GTK+ handles the keys itself and never passes them to the menu:
// the key binding stays the one that acts on a key press.

// tags for the items that are no key binding
#  define MACOS_MENU_QUIT -1
#  define MACOS_MENU_HELP -2

#  define MACOS_EVENT_MODIFIER_SHIFT (1 << 17)
#  define MACOS_EVENT_MODIFIER_CONTROL (1 << 18)
#  define MACOS_EVENT_MODIFIER_OPTION (1 << 19)
#  define MACOS_EVENT_MODIFIER_COMMAND (1 << 20)

static id macos_string(const gchar *string)
{
	return ((id (*)(Class, SEL, const char *))objc_msgSend)
		(objc_getClass("NSString"), sel_registerName("stringWithUTF8String:"), string? string: "");
}

// The window an item of the menu bar acts on: the one with the focus
static struct Window *macos_menu_window(void)
{
	GtkWidget *window = active_window? active_window: last_active_window;
	struct Window *win_data = NULL;
	if (window) win_data = (struct Window *)g_object_get_data(G_OBJECT(window), "Win_Data");
	if ((win_data==NULL) && window_list) win_data = window_list->data;
	return win_data;
}

static gboolean macos_activate(gpointer data);

// Run from the main loop: AppKit calls the action while it tracks the menu.
static gboolean macos_menu_activate(gpointer data)
{
	gint tag = GPOINTER_TO_INT(data);
	if (tag == MACOS_MENU_QUIT) return macos_quit(NULL);

	if (tag == MACOS_MENU_HELP)
	{
		// the Usage dialog: usage, key bindings, license, about
		struct Window *help_window = macos_menu_window();
		if (help_window && help_window->window)
		{
			GtkWidget *menu_active_window_orig = menu_active_window;
			menu_active_window = help_window->window;
			dialog(help_window->window, USAGE_MESSAGE);
			menu_active_window = menu_active_window_orig;
		}
		return FALSE;
	}

	struct Window *win_data = macos_menu_window();
	if (win_data && win_data->window && (tag >= 0) && (tag < KEYS))
	{
		GtkWidget *menu_active_window_orig = menu_active_window;
		menu_active_window = win_data->window;
		deal_key_press(win_data->window, tag, win_data);
		menu_active_window = menu_active_window_orig;
		// From the Dock menu LilyTerm may not be the active application:
		// the new window would open behind the one in front.
		if (tag == KEY_NEW_WINDOW) macos_activate(NULL);
	}
	return FALSE;
}

// the action of the items: -[LilyTermMenuTarget menuAction:sender]
static void macos_menu_action(id self, SEL cmd, id sender)
{
	glong tag = ((glong (*)(id, SEL))objc_msgSend)(sender, sel_registerName("tag"));
	g_idle_add(macos_menu_activate, GINT_TO_POINTER((gint) tag));
}

// -[LilyTermMenuTarget validateMenuItem:]: the items act on the terminal
// window with the focus, so only while one has it (or no window has it). With
// the About panel in front, Cmd C would copy from the terminal otherwise:
// AppKit gives the menu the keys that GTK+ does not take.
static BOOL macos_menu_validate(id self, SEL cmd, id item)
{
	// A new window and Quit act on no terminal: they are always there
	glong tag = ((glong (*)(id, SEL))objc_msgSend)(item, sel_registerName("tag"));
	if ((tag == KEY_NEW_WINDOW) || (tag == MACOS_MENU_QUIT)) return (BOOL) 1;

	id app = ((id (*)(Class, SEL))objc_msgSend)(objc_getClass("NSApplication"), sel_registerName("sharedApplication"));
	id key_window = ((id (*)(id, SEL))objc_msgSend)(app, sel_registerName("keyWindow"));
	if (key_window == NULL) return (BOOL) 1;
	// GTK+ makes its windows of class GdkQuartzNSWindow
	return (BOOL) g_str_has_prefix(object_getClassName(key_window), "Gdk");
}

static id macos_menu_new(const gchar *title)
{
	id menu = ((id (*)(Class, SEL))objc_msgSend)(objc_getClass("NSMenu"), sel_registerName("alloc"));
	return ((id (*)(id, SEL, id))objc_msgSend)(menu, sel_registerName("initWithTitle:"), macos_string(title));
}

static void macos_menu_add_separator(id menu)
{
	id item = ((id (*)(Class, SEL))objc_msgSend)(objc_getClass("NSMenuItem"), sel_registerName("separatorItem"));
	((void (*)(id, SEL, id))objc_msgSend)(menu, sel_registerName("addItem:"), item);
}

// An item with ACTION for the responder chain (target nil: NSApp, the window).
// ACTION NULL: an item that only holds a submenu.
static id macos_menu_add_item(id menu, const gchar *title, const gchar *action, const gchar *key, gulong mask)
{
	id item = ((id (*)(Class, SEL))objc_msgSend)(objc_getClass("NSMenuItem"), sel_registerName("alloc"));
	item = ((id (*)(id, SEL, id, SEL, id))objc_msgSend)
		(item, sel_registerName("initWithTitle:action:keyEquivalent:"),
		 macos_string(title), action? sel_registerName(action): (SEL) NULL, macos_string(key));
	if (key && key[0])
		((void (*)(id, SEL, gulong))objc_msgSend)(item, sel_registerName("setKeyEquivalentModifierMask:"), mask);
	((void (*)(id, SEL, id))objc_msgSend)(menu, sel_registerName("addItem:"), item);
	((void (*)(id, SEL))objc_msgSend)(item, sel_registerName("release"));
	return item;
}

// The key equivalent (as AppKit shows it) of key binding TYPE, if it is a Cmd key
static void macos_key_equivalent(struct Window *win_data, gint type, gchar key[8], gulong *mask)
{
	key[0] = '\0';
	*mask = 0;
	if ((type < 0) || (type >= KEYS)) return;
	guint mods = win_data->user_keys[type].mods;
	guint keyval = win_data->user_keys[type].key;
	if ((! (mods & COMMAND_MASK)) || (keyval == 0)) return;

	gunichar c = gdk_keyval_to_unicode(gdk_keyval_to_lower(keyval));
	if ((c <= ' ') || (c >= 0x7f)) return;
	key[0] = (gchar) c;
	key[1] = '\0';
	*mask = MACOS_EVENT_MODIFIER_COMMAND;
	if (mods & GDK_CONTROL_MASK) *mask |= MACOS_EVENT_MODIFIER_CONTROL;
	if (mods & GDK_MOD1_MASK) *mask |= MACOS_EVENT_MODIFIER_OPTION;
	// "{" is a shifted key already; only a letter needs Shift
	if ((mods & GDK_SHIFT_MASK) && g_ascii_isalpha(c)) *mask |= MACOS_EVENT_MODIFIER_SHIFT;
}

// An item that does what key binding TYPE does
static void macos_menu_add_key(id menu, id target, struct Window *win_data, const gchar *title, gint type)
{
	gchar key[8];
	gulong mask;
	macos_key_equivalent(win_data, type, key, &mask);
	id item = macos_menu_add_item(menu, title, "menuAction:", key, mask);
	((void (*)(id, SEL, id))objc_msgSend)(item, sel_registerName("setTarget:"), target);
	((void (*)(id, SEL, glong))objc_msgSend)(item, sel_registerName("setTag:"), (glong) type);
}

// A menu of the menu bar
static id macos_menu_bar_add(id menu_bar, const gchar *title)
{
	id menu = macos_menu_new(title);
	id item = macos_menu_add_item(menu_bar, title, NULL, "", 0);
	((void (*)(id, SEL, id))objc_msgSend)(item, sel_registerName("setSubmenu:"), menu);
	((void (*)(id, SEL))objc_msgSend)(menu, sel_registerName("release"));
	return menu;
}

// ---- The menu of the Dock icon ----
//
// AppKit asks the delegate of NSApp for the items it adds to the menu of the
// Dock icon (-applicationDockMenu:), as [New Window] in Terminal.app. GTK+ 3
// sets no delegate (only GtkApplication does): LilyTerm sets its own.

// lives as long as LilyTerm
static id macos_dock_menu = NULL;

// -[LilyTermAppDelegate applicationDockMenu:]
static id macos_application_dock_menu(id self, SEL cmd, id sender)
{
	return macos_dock_menu;
}

static void macos_create_dock_menu(id target)
{
	macos_dock_menu = macos_menu_new("");
	id item = macos_menu_add_item(macos_dock_menu, _("New Window"), "menuAction:", "", 0);
	((void (*)(id, SEL, id))objc_msgSend)(item, sel_registerName("setTarget:"), target);
	((void (*)(id, SEL, glong))objc_msgSend)(item, sel_registerName("setTag:"), (glong) KEY_NEW_WINDOW);

	SEL dock_menu = sel_registerName("applicationDockMenu:");
	id app = ((id (*)(Class, SEL))objc_msgSend)(objc_getClass("NSApplication"), sel_registerName("sharedApplication"));
	id delegate = ((id (*)(id, SEL))objc_msgSend)(app, sel_registerName("delegate"));
	if (delegate)
	{
		// a delegate of a newer GTK+: give it the method, unless it has one
		class_addMethod(object_getClass(delegate), dock_menu, (IMP)macos_application_dock_menu, "@@:@");
		return;
	}
	Class delegate_class = objc_allocateClassPair(objc_getClass("NSObject"), "LilyTermAppDelegate", 0);
	if (delegate_class==NULL) return;
	class_addMethod(delegate_class, dock_menu, (IMP)macos_application_dock_menu, "@@:@");
	objc_registerClassPair(delegate_class);
	// NSApp does not retain its delegate: this one lives as long as LilyTerm
	delegate = ((id (*)(Class, SEL))objc_msgSend)(delegate_class, sel_registerName("new"));
	((void (*)(id, SEL, id))objc_msgSend)(app, sel_registerName("setDelegate:"), delegate);
}

// After the first window is up: the key equivalents come from its profile.
static gboolean macos_create_menu_bar(gpointer data)
{
	struct Window *win_data = macos_menu_window();
	if (win_data==NULL) return FALSE;

	Class target_class = objc_allocateClassPair(objc_getClass("NSObject"), "LilyTermMenuTarget", 0);
	if (target_class==NULL) return FALSE;
	class_addMethod(target_class, sel_registerName("menuAction:"), (IMP)macos_menu_action, "v@:@");
	// the type of BOOL: "B" on Apple Silicon, "c" on Intel
	class_addMethod(target_class, sel_registerName("validateMenuItem:"), (IMP)macos_menu_validate,
#  if defined(__arm64__) || defined(__aarch64__)
			"B@:@");
#  else
			"c@:@");
#  endif
	objc_registerClassPair(target_class);
	// it lives as long as LilyTerm
	id target = ((id (*)(Class, SEL))objc_msgSend)(target_class, sel_registerName("new"));

	id menu_bar = macos_menu_new("");
	gchar *title;

	// the application menu: its title is the name of the application anyway
	id menu = macos_menu_bar_add(menu_bar, PACKAGE);
	title = g_strdup_printf(_("About %s"), PACKAGE);
	macos_menu_add_item(menu, title, "orderFrontStandardAboutPanel:", "", 0);
	g_free(title);
	macos_menu_add_separator(menu);
	// The Services menu: AppKit fills it with the services of the system,
	// LilyTerm only gives it a place in the application menu
	id services = macos_menu_new(_("Services"));
	id services_item = macos_menu_add_item(menu, _("Services"), NULL, "", 0);
	((void (*)(id, SEL, id))objc_msgSend)(services_item, sel_registerName("setSubmenu:"), services);
	((void (*)(id, SEL))objc_msgSend)(services, sel_registerName("release"));
	macos_menu_add_separator(menu);
	title = g_strdup_printf(_("Hide %s"), PACKAGE);
	macos_menu_add_item(menu, title, "hide:", "h", MACOS_EVENT_MODIFIER_COMMAND);
	g_free(title);
	macos_menu_add_item(menu, _("Hide Others"), "hideOtherApplications:", "h",
			    MACOS_EVENT_MODIFIER_COMMAND | MACOS_EVENT_MODIFIER_OPTION);
	macos_menu_add_item(menu, _("Show All"), "unhideAllApplications:", "", 0);
	macos_menu_add_separator(menu);
	title = g_strdup_printf(_("Quit %s"), PACKAGE);
	id quit = macos_menu_add_item(menu, title, "menuAction:", "q", MACOS_EVENT_MODIFIER_COMMAND);
	g_free(title);
	((void (*)(id, SEL, id))objc_msgSend)(quit, sel_registerName("setTarget:"), target);
	((void (*)(id, SEL, glong))objc_msgSend)(quit, sel_registerName("setTag:"), (glong) MACOS_MENU_QUIT);

	menu = macos_menu_bar_add(menu_bar, _("Shell"));
	macos_menu_add_key(menu, target, win_data, _("New Window"), KEY_NEW_WINDOW);
	macos_menu_add_key(menu, target, win_data, _("New Tab"), KEY_NEW_TAB);
	macos_menu_add_separator(menu);
	macos_menu_add_key(menu, target, win_data, _("Split Right"), KEY_SPLIT_RIGHT);
	macos_menu_add_key(menu, target, win_data, _("Split Down"), KEY_SPLIT_DOWN);
	macos_menu_add_key(menu, target, win_data, _("Next Pane"), KEY_NEXT_PANE);
	macos_menu_add_key(menu, target, win_data, _("Close Pane"), KEY_CLOSE_PANE);
	macos_menu_add_separator(menu);
	macos_menu_add_key(menu, target, win_data, _("Rename Tab..."), KEY_EDIT_LABEL);
	macos_menu_add_key(menu, target, win_data, _("Close Tab"), KEY_CLOSE_TAB);

	menu = macos_menu_bar_add(menu_bar, _("Edit"));
	macos_menu_add_key(menu, target, win_data, _("Copy"), KEY_COPY_CLIPBOARD);
	macos_menu_add_key(menu, target, win_data, _("Paste"), KEY_PASTE_CLIPBOARD);
	macos_menu_add_key(menu, target, win_data, _("Select All"), KEY_SELECT_ALL);
	macos_menu_add_separator(menu);
	// Find as a submenu of its own, as Terminal.app has it
	id find_menu = macos_menu_new(_("Find"));
	id find_item = macos_menu_add_item(menu, _("Find"), NULL, "", 0);
	((void (*)(id, SEL, id))objc_msgSend)(find_item, sel_registerName("setSubmenu:"), find_menu);
	((void (*)(id, SEL))objc_msgSend)(find_menu, sel_registerName("release"));
	macos_menu_add_key(find_menu, target, win_data, _("Find..."), KEY_FIND);
	macos_menu_add_key(find_menu, target, win_data, _("Find Next"), KEY_FIND_NEXT);
	macos_menu_add_key(find_menu, target, win_data, _("Find Previous"), KEY_FIND_PREV);
	macos_menu_add_separator(menu);
	macos_menu_add_key(menu, target, win_data, _("Clear Scrollback"), KEY_CLEAN_SCROLLBACK_LINES);

	menu = macos_menu_bar_add(menu_bar, _("View"));
	macos_menu_add_key(menu, target, win_data, _("Bigger"), KEY_INCREASE_FONT_SIZE);
	macos_menu_add_key(menu, target, win_data, _("Smaller"), KEY_DECREASE_FONT_SIZE);
	macos_menu_add_key(menu, target, win_data, _("Default Size"), KEY_RESET_FONT_SIZE);
	macos_menu_add_separator(menu);
	macos_menu_add_key(menu, target, win_data, _("Full Screen"), KEY_FULL_SCREEN);

	// AppKit adds the list of the windows to the Window menu
	id window_menu = macos_menu_bar_add(menu_bar, _("Window"));
	macos_menu_add_item(window_menu, _("Minimize"), "performMiniaturize:", "m", MACOS_EVENT_MODIFIER_COMMAND);
	macos_menu_add_item(window_menu, _("Zoom"), "performZoom:", "", 0);
	macos_menu_add_separator(window_menu);
	macos_menu_add_key(window_menu, target, win_data, _("Show Previous Tab"), KEY_PREV_TAB);
	macos_menu_add_key(window_menu, target, win_data, _("Show Next Tab"), KEY_NEXT_TAB);
	macos_menu_add_separator(window_menu);
	macos_menu_add_item(window_menu, _("Bring All to Front"), "arrangeInFront:", "", 0);

	menu = macos_menu_bar_add(menu_bar, _("Help"));
	id help_item = macos_menu_add_item(menu, _("LilyTerm Help"), "menuAction:", "", 0);
	((void (*)(id, SEL, id))objc_msgSend)(help_item, sel_registerName("setTarget:"), target);
	((void (*)(id, SEL, glong))objc_msgSend)(help_item, sel_registerName("setTag:"), (glong) MACOS_MENU_HELP);

	id app = ((id (*)(Class, SEL))objc_msgSend)(objc_getClass("NSApplication"), sel_registerName("sharedApplication"));
	((void (*)(id, SEL, id))objc_msgSend)(app, sel_registerName("setMainMenu:"), menu_bar);
	((void (*)(id, SEL, id))objc_msgSend)(app, sel_registerName("setWindowsMenu:"), window_menu);
	((void (*)(id, SEL, id))objc_msgSend)(app, sel_registerName("setServicesMenu:"), services);
	((void (*)(id, SEL))objc_msgSend)(menu_bar, sel_registerName("release"));

	macos_create_dock_menu(target);
	return FALSE;
}

// GTK+ 3 only activates the application on a click, so the first window
// would open behind the terminal LilyTerm was started from.
static gboolean macos_activate(gpointer data)
{
	id app = ((id (*)(Class, SEL))objc_msgSend)(objc_getClass("NSApplication"), sel_registerName("sharedApplication"));
	((void (*)(id, SEL, BOOL))objc_msgSend)(app, sel_registerName("activateIgnoringOtherApps:"), (BOOL)1);
	return FALSE;
}
#endif

// GTK+ 3 on macOS ignores the window icon for the Dock, draws the menus
// without a background, does not bring the application to the front and
// ignores [Quit] in the Dock (only GtkApplication handles it). Fix them
// through AppKit and CSS.
void init_macos(void)
{
#ifdef __APPLE__
#ifdef DETAIL
	g_debug("! Launch init_macos()");
#endif
	g_idle_add(macos_activate, NULL);
	g_idle_add(macos_create_menu_bar, NULL);

	Class handler_class = objc_allocateClassPair(objc_getClass("NSObject"), "LilyTermQuitHandler", 0);
	Class manager_class = objc_getClass("NSAppleEventManager");
	if (handler_class && manager_class)
	{
		SEL handle_quit = sel_registerName("handleQuit:withReplyEvent:");
		class_addMethod(handler_class, handle_quit, (IMP)macos_quit_event, "v@:@@");
		objc_registerClassPair(handler_class);
		id handler = ((id (*)(Class, SEL))objc_msgSend)(handler_class, sel_registerName("new"));
		id manager = ((id (*)(Class, SEL))objc_msgSend)(manager_class, sel_registerName("sharedAppleEventManager"));
		((void (*)(id, SEL, id, SEL, uint32_t, uint32_t))objc_msgSend)
			(manager, sel_registerName("setEventHandler:andSelector:forEventClass:andEventID:"),
			 handler, handle_quit, MACOS_EVENT_CLASS_CORE, MACOS_EVENT_ID_QUIT);
	}

	Class app_class = objc_getClass("NSApplication");
	Class image_class = objc_getClass("NSImage");
	Class string_class = objc_getClass("NSString");
	if (app_class && image_class && string_class && g_file_test(ICON_PATH, G_FILE_TEST_IS_REGULAR))
	{
		id path = ((id (*)(Class, SEL, const char *))objc_msgSend)
				(string_class, sel_registerName("stringWithUTF8String:"), ICON_PATH);
		id image = ((id (*)(Class, SEL))objc_msgSend)(image_class, sel_registerName("alloc"));
		image = ((id (*)(id, SEL, id))objc_msgSend)(image, sel_registerName("initWithContentsOfFile:"), path);
		if (image)
		{
			id app = ((id (*)(Class, SEL))objc_msgSend)(app_class, sel_registerName("sharedApplication"));
			((void (*)(id, SEL, id))objc_msgSend)(app, sel_registerName("setApplicationIconImage:"), image);
			((void (*)(id, SEL))objc_msgSend)(image, sel_registerName("release"));
		}
	}

	GdkScreen *screen = gdk_screen_get_default();
	if (screen)
	{
		GtkCssProvider *css = gtk_css_provider_new();
		if (gtk_css_provider_load_from_data(css,
						    "menu, .menu, .context-menu { background-color: @theme_bg_color; }\n"
						    "window.popup { background-color: @theme_bg_color; }\n",
						    -1, NULL))
			gtk_style_context_add_provider_for_screen(screen, GTK_STYLE_PROVIDER(css),
								  GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
		g_object_unref(css);
	}
#endif
}

gboolean window_quit(GtkWidget *window, GdkEvent *event, struct Window *win_data)
{
#ifdef DETAIL
	g_debug("! Launch window_quit() with window = %p, win_data = %p", window, win_data);
#endif
#ifdef SAFEMODE
	if ((window==NULL) || (win_data==NULL)) return TRUE;
#endif
	menu_active_window = window;
	if (win_data->confirm_to_kill_running_command)
	{
		gint total_page = gtk_notebook_get_n_pages(GTK_NOTEBOOK(win_data->notebook));
		if (total_page>1)
		{
			if (win_data->confirm_to_close_multi_tabs)
				// confirm to close multi pages.
				dialog(NULL, CONFIRM_TO_CLOSE_MULTI_PAGES);
			else
				close_multi_tabs(win_data, FALSE);
		}
		else
			close_page(win_data->current_vte, CLOSE_WITH_WINDOW_CLOSE_BUTTON);
	}
	else
	{
		force_to_quit=TRUE;
		close_page(win_data->current_vte, CLOSE_TAB_NORMAL);
	}

	// It will be segmentation fault if retrun FALSE
	return TRUE;
}

GString *close_multi_tabs(struct Window *win_data, int window_no)
{
#ifdef DETAIL
	g_debug("! Launch close_multi_tabs() with win_data = %p", win_data);
#endif
#ifdef SAFEMODE
	if (win_data==NULL) return NULL;
#endif
	gint i;
	gint total_page = -1;
#ifdef SAFEMODE
	if (win_data->notebook)
#endif
		total_page = gtk_notebook_get_n_pages(GTK_NOTEBOOK(win_data->notebook));
	struct Page *page_data = NULL;

	if (((! force_to_quit) && (total_page>1)) || window_no)
	{
		GString *child_process_list = g_string_new(NULL);
		process_data = g_new0(struct Process_Data, PID_MAX_DEFAULT);
#ifdef SAFEMODE
		if (process_data==NULL) return child_process_list;
#endif
		GPtrArray *all_pages = get_pages_in_window(win_data);
		for (i=0; i<all_pages->len; i++)
		{
			page_data = g_ptr_array_index(all_pages, i);
#ifdef SAFEMODE
			if (page_data==NULL) continue;
#endif
			// the tab number, as the user sees it. Panes of a tab share it.
			if (window_no)
				child_process_list = get_child_process_list(win_data->window, window_no, page_data->page_no+1,
									    child_process_list, page_data->pid,
									    win_data, TRUE);
			else
				child_process_list = get_child_process_list(0, 0, page_data->page_no+1, child_process_list,
									    page_data->pid, win_data, TRUE);
		}
		g_ptr_array_unref(all_pages);
		if (window_no)
		{
			clean_process_data();
			return child_process_list;
		}
#ifdef SAFEMODE
		if (child_process_list && child_process_list->len)
#else
		if (child_process_list->len)
#endif
		{
			if (! display_child_process_dialog (child_process_list, win_data,
							    CONFIRM_TO_CLOSE_A_WINDOW_WITH_CHILD_PROCESS))
			{
				g_string_free(child_process_list, TRUE);
				clean_process_data();
				return NULL;
			}
		}
		g_string_free(child_process_list, TRUE);
	}

	// close every pane, the last one first. The list is a snapshot:
	// closing the last pane of the window frees win_data.
	GPtrArray *all_pages = get_pages_in_window(win_data);
	for (i=all_pages->len-1; i>-1; i--)
	{
		page_data = g_ptr_array_index(all_pages, i);
		if (close_page(page_data->vte, CLOSE_WITH_WINDOW_CLOSE_BUTTON)==FALSE)
			break;
	}
	g_ptr_array_unref(all_pages);
	force_to_quit = FALSE;
	clean_process_data();
	return NULL;
}

void clean_process_data(void)
{
#ifdef DETAIL
	g_debug("! Launch clean_process_data()");
#endif
	if (process_data)
	{
		gint i;
		for (i=0; i<PID_MAX_DEFAULT; i++)
			g_free(process_data[i].cmd);
		g_free(process_data);
		process_data = NULL;
		exceed_PID_MAX_DEFAULT = FALSE;
	}
}

gboolean display_child_process_dialog (GString *child_process_list, struct Window *win_data, gsize style)
{
#ifdef SAFEMODE
	if ((child_process_list==NULL) || (win_data==NULL)) return TRUE;
#endif
#ifdef DETAIL
	g_debug("! Launch display_child_process_dialog() with child_process_list = %s, win_data = %p, style = %ld",
		child_process_list->str, win_data, (long)style);
#endif
	gchar *old_temp_data = win_data->temp_data;
	win_data->temp_data = child_process_list->str;

	gboolean return_value = (dialog(NULL, style) == GTK_RESPONSE_OK);

	win_data->temp_data = old_temp_data;
	return return_value;
}

// window: shows "Window #%d" in process_list. don't show if 0.
// page_no: shows "Page #%d" in process_list. don't show if 0.
// pid: the root pid of this page
// tpgid: the foreground command of this page
// show_foreground: check tpgid=pid or not
// entry_pid: the pid list of /proc
// The pids of all processes. Free it with g_array_free(pids, TRUE).
static GArray *get_all_pids(void)
{
	GArray *pids = g_array_new(FALSE, FALSE, sizeof(pid_t));
#ifdef __APPLE__
	gint count = proc_listallpids(NULL, 0);
	if (count > 0)
	{
		// room for the processes started meanwhile
		count += 64;
		pid_t *buffer = g_new0(pid_t, count);
		gint got = proc_listallpids(buffer, count * sizeof(pid_t));
		if (got > 0) g_array_append_vals(pids, buffer, MIN(got, count));
		g_free(buffer);
	}
#else
	// man 5 proc for more details
	GDir *dir = g_dir_open ("/proc", 0, NULL);
	if (dir)
	{
		const gchar *entry;
		while ((entry = g_dir_read_name(dir)) != NULL)
		{
			pid_t pid = atoi(entry);
			if (pid > 0) g_array_append_val(pids, pid);
		}
		g_dir_close(dir);
	}
#endif
	return pids;
}

// entry_tpgid: the the foreground command of entry_pid
// ppid: the parent of entry_tpgid
// cmd: the cmd of entry_tpgid
GString *get_child_process_list(GtkWidget *window, gint window_no, gint page_no, GString *process_list, pid_t pid, struct Window *win_data, gboolean show_foreground)
{
#ifdef SAFEMODE
	if (win_data==NULL) return NULL;
	if (process_list==NULL) process_list = g_string_new(NULL);
	if (process_list==NULL) return NULL;
#endif
#ifdef DETAIL
	g_debug("! Launch get_child_process_list() with window = %p, page_no = %d, process_list = %s, "
		"pid = %d, win_data = %p, show_foreground = %d",
		window, page_no, process_list->str, pid, win_data, show_foreground);
#endif
	// Don't return foreground running process
	if (! proc_exist) return process_list;

	GArray *pids = get_all_pids();
	guint n;
	for (n=0; n<pids->len; n++)
	{
		pid_t entry_pid = g_array_index(pids, pid_t, n);
		gchar **stats = NULL;
		struct Process_Data entry_data = {0};
		gchar *uncached_cmd = NULL;
#ifdef SAFEMODE
		if (entry_pid<PID_MAX_DEFAULT && process_data)
#else
		if (entry_pid<PID_MAX_DEFAULT)
#endif
		{
			// Trying to check if we have done before
			if (process_data[entry_pid].ppid==0)
				stats = set_process_data (entry_pid,
							  &(process_data[entry_pid].ppid),
							  &(process_data[entry_pid].cmd));
			entry_data.ppid = process_data[entry_pid].ppid;
			entry_data.cmd = process_data[entry_pid].cmd;
		}
		else
		{
			stats = set_process_data (entry_pid, &(entry_data.ppid), &(entry_data.cmd));
			exceed_PID_MAX_DEFAULT = TRUE;
			// no cache for this pid: entry_data.cmd is ours to free
			uncached_cmd = entry_data.cmd;
		}

		if (entry_data.ppid)
		{

			if ((pid == entry_data.ppid) || (pid == entry_pid))
			{
				pid_t entry_tpgid = get_tpgid(entry_pid);
				// g_debug("Checkig the child process with "
				//	"pid = %d, entry_pid = %d, entry_data.ppid = %d, entry_tpgid = %d, "
				//	"cmd of entry_pid = %s, show_foreground = %d",
				//	pid, entry_pid, entry_data.ppid, entry_tpgid, entry_data.cmd,
				if (((pid != entry_pid) && (entry_pid != entry_tpgid) &&
				     (! check_string_in_array(entry_data.cmd, win_data->running_process_whitelists))) ||
				    (show_foreground && (pid == entry_pid) && (entry_pid == entry_tpgid) &&
				     (! check_string_in_array(entry_data.cmd, win_data->running_process_whitelists))))
				{
#ifdef SAFEMODE
					if (entry_pid<PID_MAX_DEFAULT && process_data)
#else
					if (entry_pid<PID_MAX_DEFAULT)
#endif
					{
						process_data[entry_pid].window = window;
						process_data[entry_pid].page_no = page_no;
					}
					gchar *cmdline = get_cmdline(entry_pid);
					if (cmdline)
					{
						if (window)
							g_string_append_printf(process_list ,
									       _("\tWindow #%d, Page #%d: (%d) %s\n"),
									       window_no, page_no, entry_pid, cmdline);
						else if (page_no)
							g_string_append_printf(process_list ,
									       _("\tPage #%d: (%d) %s\n"),
									       page_no, entry_pid, cmdline);
						else
							g_string_append_printf(process_list ,
									       "\t(%d) %s\n",
									       entry_pid, cmdline);
					}
					g_free(cmdline);
				}
				if (pid != entry_pid)
					process_list = get_child_process_list(window, window_no, page_no, process_list,
									      entry_pid, win_data, show_foreground);
			}
		}
		g_strfreev(stats);
		g_free(uncached_cmd);
	}
	g_array_free(pids, TRUE);
	return process_list;
}

char **set_process_data (pid_t entry_pid, gint *ppid, StrAddr **cmd)
{
#ifdef SAFEMODE
	if (ppid==NULL) return NULL;
#endif
#ifdef FULL
	if (ppid)
		g_debug("! Launch set_process_data() with entry_pid = %d, ppid = %d, cmd = %s", entry_pid, *ppid, *cmd);
	else
		g_debug("! Launch set_process_data() with entry_pid = %d, ppid = (%p), cmd = %s", entry_pid, ppid, *cmd);
#endif
	char **stats = get_pid_stat(entry_pid, 7);
	if (stats)
	{
		*ppid = atoi(stats[5]);
		// the ppid of init(1) = 0
		if (*ppid==0)
			*ppid = -1;
		*cmd = g_strdup(stats[2]);
	}
	return stats;
}

gboolean window_option(struct Window *win_data, gchar *encoding, int argc, char *argv[])
{
#ifdef DETAIL
	g_debug("! Launch window_option() with win_data = %p, encoding = %s, argc = %d", win_data, encoding, argc);
	print_array("! Launch window_option() with argv", argv);
#endif
#ifdef SAFEMODE
	if ((win_data==NULL) || (argv==NULL)) return FALSE;
#endif
	win_data->init_tab_number = 1;
	win_data->profile = get_user_profile_path(win_data, argc, argv);
	gchar *window_role = NULL;

	gint i;
	gint getting_tab_name_argc = -1;
	for (i=0; i<argc; i++)
	{
#ifdef SAFEMODE
		if (argv[i]==NULL) break;
#endif

		if ((!strcmp(argv[i], "-T")) || (!strcmp(argv[i], "--title")))
		{
			if (++i==argc)
				g_critical("missing window title after -T/--title!\n");
			else
			{
				gchar *window_title = convert_str_to_utf8(argv[i], encoding);
#ifdef SAFEMODE
				if (window_title)
				{
#endif
					win_data->custom_window_title_str = window_title;
					update_window_title(win_data->window, win_data->custom_window_title_str,
							    win_data->window_title_append_package_name);
#ifdef SAFEMODE
				}
#endif
			}
		}
		else if ((!strcmp(argv[i], "-R")) || (!strcmp(argv[i], "--role")))
		{
			if (++i==argc)
				g_critical("missing window role after -R/--role!\n");
			else
			{
				window_role = convert_str_to_utf8(argv[i], encoding);
#ifdef SAFEMODE
				if ((window_role) && (win_data->window))
#endif
					gtk_window_set_role (GTK_WINDOW (win_data->window), window_role);

			}
		}
		else if ((!strcmp(argv[i], "-t")) || (!strcmp(argv[i], "--tab")))
		{
			if (++i==argc)
				g_critical("missing tab number after -t/--tab!\n");
			else
				win_data->init_tab_number = atoi(argv[i]);
			if (win_data->init_tab_number<1)
				win_data->init_tab_number=1;
		}
		else if ((!strcmp(argv[i], "-l")) || (!strcmp(argv[i], "-ls")) || (!strcmp(argv[i], "--login")))
		{
			win_data->login_shell = TRUE;
		}
		else if (!strcmp(argv[i], "-ut"))
		{
			win_data->utmp = TRUE;
		}
		else if ((!strcmp(argv[i], "-H")) || (!strcmp(argv[i], "--hold")))
		{
			win_data->hold = TRUE;
		}
		else if ((!strcmp(argv[i], "-e")) || (!strcmp(argv[i], "-x")) ||
			 (!strcmp(argv[i], "-E")) || (!strcmp(argv[i], "-X")) ||
		         (!strcmp(argv[i], "--execute")))
		{
			gboolean confirm_to_execute_command = ! ((!strcmp(argv[i], "-E")) || (!strcmp(argv[i], "-X")));

			if (++i==argc)
				g_critical("missing command after -e/-x/-E/-X/--execute option!\n");
			else
			{
				init_prime_user_datas(win_data);
				if (win_data->profile)
				{
					GKeyFile *keyfile = g_key_file_new();
					GError *error = NULL;
					if (g_key_file_load_from_file(keyfile, win_data->profile,
								      G_KEY_FILE_NONE, &error))
						get_prime_user_settings(keyfile, win_data, encoding);
					else
						profile_is_invalid_dialog(error, win_data);
					g_key_file_free(keyfile);
				}
				win_data->executable_command_whitelists = split_string(win_data->executable_command_whitelist,
							   "\t", -1);
				gboolean execute_command = TRUE;
				if (win_data->confirm_to_execute_command &&
				    confirm_to_execute_command &&
				    confirm_to_execute &&
				    (! check_string_in_array(argv[i], win_data->executable_command_whitelists)))
				{
					gint j;
					GString *arg_str = g_string_new(NULL);
					for (j=0; j<argc-i; j++)
					{
						g_string_append_printf(arg_str, "%s", argv[i+j]);
						if (j<argc-i-1)
							g_string_append(arg_str, " ");
					}
					gchar *old_temp_data = win_data->temp_data;
#ifdef SAFEMODE
					if (arg_str==NULL)
						win_data->temp_data = convert_str_to_utf8(NULL, encoding);
					else
#endif
						win_data->temp_data = convert_str_to_utf8(arg_str->str, encoding);

					GtkWidget *menu_active_window_orig = menu_active_window;
					menu_active_window = win_data->window;
					execute_command = (dialog (NULL, CONFIRM_TO_EXECUTE_COMMAND) == GTK_RESPONSE_OK);
					menu_active_window = menu_active_window_orig;

					g_free(win_data->temp_data);
					win_data->temp_data = old_temp_data;
					g_string_free(arg_str, TRUE);

					if (! execute_command)
					{
						return FALSE;
					}
				}

				// IMPORTANT!

				// execute_command will always be TRUE here.
				win_data->command = argv[i];
				win_data->argv = &(argv[i]);
				win_data->argc = argc-i;

				// gint j;
			}
			break;
		}
		else if ((!strcmp(argv[i], "-d")) || (!strcmp(argv[i], "--directory")))
		{
			if (++i==argc)
				g_critical("missing tab number after -d/--directory!\n");
			else
			{
				g_free(win_data->init_dir);
				win_data->init_dir = g_strdup(argv[i]);
			}
		}
		else if ((!strcmp(argv[i], "-g")) || (!strcmp(argv[i], "--geometry")))
		{
			if (++i==argc)
				g_critical("missing window title after -g/--geometry!\n");
			else
			{
				g_free(win_data->geometry);
				win_data->geometry = g_strdup(argv[i]);
			}
		}
		else if (!strcmp(argv[i], "--safe-mode"))
			safe_mode=TRUE;
		else if ((!strcmp(argv[i], "-j")) || (!strcmp(argv[i], "--join")))
			win_data->join_as_new_tab = 1;
		else if (!strcmp(argv[i], "-J"))
			win_data->join_as_new_tab = -1;
		else if ((!strcmp(argv[i], "-n")) || (!strcmp(argv[i], "--tab_names")))
		{
			if (i==(argc-1))
				g_critical("missing tab names after -n/--tab_names!\n");
			getting_tab_name_argc = i+1;
		}
		else if (getting_tab_name_argc==i)
		{
			if (win_data->custom_tab_names_str)
				g_string_append_printf(win_data->custom_tab_names_str, "%c%s", SEPARATE_CHAR, argv[i]);
			else
				win_data->custom_tab_names_str = g_string_new(argv[i]);
			getting_tab_name_argc = i+1;
		}
	}

	if (win_data->custom_tab_names_str)
	{
		win_data->custom_tab_names_strs = split_string(win_data->custom_tab_names_str->str, SEPARATE_STR, -1);
		win_data->custom_tab_names_total = count_char_in_string(win_data->custom_tab_names_str->str, SEPARATE_CHAR) + 1;
		if (win_data->init_tab_number<win_data->custom_tab_names_total)
			win_data->init_tab_number = win_data->custom_tab_names_total;
	}

	if (window_role)
		g_free(window_role);
	else
	{
#ifdef SAFEMODE
		if (win_data->window)
#endif
			gtk_window_set_role (GTK_WINDOW (win_data->window), PACKAGE);
	}

	return TRUE;
}

// The key binding for KEYVAL with MODS, or -1. With the key bindings off,
// only the one that turns them on again.
static gint find_key_binding(struct Window *win_data, gint keyval, gint mods)
{
	gint i;
	for (i=0; i<KEYS; i++)
	{
		if ((! win_data->enable_key_binding) && (i != KEY_DISABLE_FUNCTION)) continue;
		if ((mods==win_data->user_keys[i].mods) && (keyval==win_data->user_keys[i].key))
			return i;
	}
	return -1;
}


gboolean window_key_press(GtkWidget *window, GdkEventKey *event, struct Window *win_data)
{
#ifdef FULL
	if (event)
		g_debug("! Launch window_key_press() with key = %X (%s), state = %X, win_data = %p",
			 event->keyval, gdk_keyval_name(event->keyval), event->state, win_data);
#endif
#ifdef SAFEMODE
	if ((win_data==NULL) || (event==NULL)) return FALSE;
#endif

	// don't check if only shift key pressed!
	// FIXME: GDK_asciitilde = 0x7e, it is for some keys like <F3> only.
	if ((event->state & SHIFT_ONLY_MASK) || (event->keyval > GDK_KEY_asciitilde))
	{
		gint keyval, mods = event->state | DUD_MASK;
		if ((event->keyval>=GDK_KEY_a) && (event->keyval<=GDK_KEY_z))
			keyval = event->keyval - GDK_KEY_a + GDK_KEY_A;
		else
			keyval = event->keyval;

		gint binding = find_key_binding(win_data, keyval, mods);
#ifdef __APPLE__
		// A Cmd key with another layout, or with Option: the key of a US keyboard
		gint us_keyval = 0;
		if (event->state & COMMAND_MASK)
		{
			us_keyval = macos_us_keyval(event->hardware_keycode, (event->state & GDK_SHIFT_MASK) != 0);
			if ((binding < 0) && us_keyval && (us_keyval != keyval))
				binding = find_key_binding(win_data, us_keyval, mods);
		}
#endif
		// In the search bar, the keys of text editing are for its entry
		gboolean in_search_bar = search_bar_has_focus(win_data);
		if (in_search_bar && search_bar_key(binding)) return FALSE;
		// deal the function key
		if (binding >= 0) return deal_key_press(window, binding, win_data);
#ifdef __APPLE__
		// No key binding took it: the keys of macOS itself. And a Cmd key is
		// never for the program in the terminal (Cmd X would type an x), but
		// Cmd X, Cmd Z, ... are for the search bar.
		if (event->state & COMMAND_MASK)
		{
			gint command_keyval = us_keyval? us_keyval: keyval;
			if (in_search_bar && (command_keyval != GDK_KEY_Q) &&
			    (command_keyval != GDK_KEY_H) && (command_keyval != GDK_KEY_M))
				return FALSE;
			return macos_command_key(window, command_keyval, event->state);
		}
#endif
	}
	return FALSE;
}

// Default function key:
//  [0] <Ctrl><~>		Disable/Enable function keys
//  [1] <Ctrl><T>		New tab
//  [2] <Ctrl><Q>		Close current tab
//  [3] <Ctrl><E>		Rename current tab
//  [4] <Ctrl><PageUp>		Switch to prev tab
//  [5] <Ctrl><PageDown>	Switch to next tab
//  [6] <Ctrl><Home>		Switch to first tab
//  [7] <Ctrl><End>		Switch to last tab
//  [8] <Ctrl><Left>		Move current page forward
//  [9] <Ctrl><Right>		Move current page backward
// [10] <Ctrl><Up>		Move current page to first
// [11] <Ctrl><Down>		Move current page to last
// [12-23] <Ctrl><F1~F12>	Switch to 1st ~ 12th tab
// [24] <Ctrl><O>		Select all the text in the Vte Terminal box
// [25] <Ctrl><X>		Copy the text to clipboard
// [26] <Ctrl><V>		Paste the text in clipboard
// [27] <Ctrl><+>		Increase the font size of current vte
// [28] <Ctrl><->		Decrease the font size of current vte
// [29] <Ctrl><Enter>		Reset the font of current tab to original size
// [30] <Alt><F11>		Asks to place window in the fullwindow/unfullwindow state
// [31] <Alt><Enter>		Asks to place window in the fullscreen/unfullscreen state
// [32] <Ctrl><PrintScreen>	Dump the runtime data of lilyterm for debug
//	<Shift><Insert>		Pase clipboard.
gboolean deal_key_press(GtkWidget *window, Key_Bindings type, struct Window *win_data)
{
#ifdef DETAIL
	g_debug("! Launch deal_key_press() with window = %p, type = %d, win_data = %p", window, type, win_data);
#endif
#ifdef SAFEMODE
	if ((win_data==NULL) || (win_data->current_vte==NULL)) return FALSE;
#endif
	gint total_page = -1;
#ifdef SAFEMODE
		if (win_data->notebook)
#endif
			total_page = gtk_notebook_get_n_pages(GTK_NOTEBOOK(win_data->notebook));
	struct Page *page_data = get_page_data_from_vte(win_data->current_vte, win_data, -1);

	// restore match_regex first...
	if (! page_data->match_regex_setted) set_hyperlink(win_data, page_data);

	switch (type)
	{
		case KEY_DISABLE_FUNCTION:
			win_data->enable_key_binding = ! win_data->enable_key_binding;
			if (win_data->enable_hyperlink)
			{
				guint i;
				GPtrArray *all_pages = get_pages_in_window(win_data);
				for (i=0; i<all_pages->len; i++)
					set_hyperlink(win_data, g_ptr_array_index(all_pages, i));
				g_ptr_array_unref(all_pages);
			}
			break;
		case KEY_NEW_TAB:
			// add a new page
			// add_page(struct Window *win_data,
			//	    struct Page *page_data_prev,
			//	    GtkWidget *menuitem_encoding,
			//	    gchar *encoding,
			//	    gchar *locale,
			//	    gchar *environments,
			//	    gchar *user_environ,
			//	    gchar *VTE_CJK_WIDTH_STR,
			//	    gboolean add_to_next)
#ifdef SAFEMODE
			if (page_data==NULL) return FALSE;
#endif
			add_page(win_data,
				 page_data,
				 NULL,
				 page_data->encoding_str,
				 page_data->encoding_str,
				 page_data->locale,
				 NULL,
				 page_data->environ,
				 page_data->VTE_CJK_WIDTH_STR,
				 win_data->new_tab_next_to_current);
			break;
		case KEY_CLOSE_TAB:
			// close page: every pane of it
			close_tab (get_page_data_from_vte(win_data->current_vte, win_data, -1), CLOSE_WITH_KEY_STRIKE);
			break;
		case KEY_EDIT_LABEL:
			// edit page's label
			dialog(NULL, EDIT_LABEL);
			break;
		case KEY_FIND:
			search_bar_show(win_data);
			break;
		case KEY_FIND_PREV:
		case KEY_FIND_NEXT:
			// with nothing to find yet: ask for it
			if ((win_data->find_string==NULL) || (win_data->find_string[0]=='\0'))
				search_bar_show(win_data);
			else
				search_find(win_data, (type==KEY_FIND_NEXT) ? FIND_NEXT : FIND_PREV);
			break;
		case KEY_PREV_TAB:
#ifdef SAFEMODE
			if (page_data==NULL) return FALSE;
#endif
			// switch to pre page
			if (page_data->page_no)
				gtk_notebook_prev_page(GTK_NOTEBOOK(win_data->notebook));
			else
				gtk_notebook_set_current_page(GTK_NOTEBOOK(win_data->notebook), total_page -1);
			break;
		case KEY_NEXT_TAB:
#ifdef SAFEMODE
			if (page_data==NULL) return FALSE;
#endif
			// switch to next page
			if (page_data->page_no == (gtk_notebook_get_n_pages(GTK_NOTEBOOK(win_data->notebook)) - 1))
				gtk_notebook_set_current_page(GTK_NOTEBOOK(win_data->notebook), 0);
			else
				gtk_notebook_next_page(GTK_NOTEBOOK(win_data->notebook));
			break;
		case KEY_FIRST_TAB:
			// switch to first page
			gtk_notebook_set_current_page(GTK_NOTEBOOK(win_data->notebook), 0);
			break;
		case KEY_LAST_TAB:
			// switch to last page
			gtk_notebook_set_current_page(GTK_NOTEBOOK(win_data->notebook), total_page-1);
			break;
		case KEY_MOVE_TAB_FORWARD:
#ifdef SAFEMODE
			if (page_data==NULL) return FALSE;
#endif
			// move current page forward
			gtk_notebook_reorder_child(GTK_NOTEBOOK(win_data->notebook), page_data->tab_box,
						   page_data->page_no -1);
			break;
		case KEY_MOVE_TAB_BACKWARD:
#ifdef SAFEMODE
			if (page_data==NULL) return FALSE;
#endif
			// move current page backward
			if (page_data->page_no == (gtk_notebook_get_n_pages(GTK_NOTEBOOK(win_data->notebook))-1))
				gtk_notebook_reorder_child(GTK_NOTEBOOK(win_data->notebook), page_data->tab_box, 0);
			else
				gtk_notebook_reorder_child(GTK_NOTEBOOK(win_data->notebook),
							   page_data->tab_box, page_data->page_no+1);
			break;
		case KEY_MOVE_TAB_FIRST:
#ifdef SAFEMODE
			if (page_data==NULL) return FALSE;
#endif
			// move current page to first
			gtk_notebook_reorder_child(GTK_NOTEBOOK(win_data->notebook), page_data->tab_box, 0);
			break;
		case KEY_MOVE_TAB_LAST:
#ifdef SAFEMODE
			if (page_data==NULL) return FALSE;
#endif
			// move current page to last
			gtk_notebook_reorder_child(GTK_NOTEBOOK(win_data->notebook), page_data->tab_box, -1);
			break;
		case KEY_SWITCH_TO_TAB_1:
		case KEY_SWITCH_TO_TAB_2:
		case KEY_SWITCH_TO_TAB_3:
		case KEY_SWITCH_TO_TAB_4:
		case KEY_SWITCH_TO_TAB_5:
		case KEY_SWITCH_TO_TAB_6:
		case KEY_SWITCH_TO_TAB_7:
		case KEY_SWITCH_TO_TAB_8:
		case KEY_SWITCH_TO_TAB_9:
		case KEY_SWITCH_TO_TAB_10:
		case KEY_SWITCH_TO_TAB_11:
		case KEY_SWITCH_TO_TAB_12:
			// switch to #%d page
			if (total_page > type-KEY_SWITCH_TO_TAB_1)
				gtk_notebook_set_current_page(GTK_NOTEBOOK(win_data->notebook), type-KEY_SWITCH_TO_TAB_1);
			break;
		case KEY_NEW_WINDOW:
			create_window(NULL, NULL, 0, 0, win_data);
			break;
		case KEY_SELECT_ALL:
			vte_terminal_select_all(VTE_TERMINAL(win_data->current_vte));
			break;
		case KEY_COPY_CLIPBOARD:
			copy_selection_to_clipboard(win_data->current_vte);
			break;
		case KEY_PASTE_CLIPBOARD:
		{
			if ( (win_data->confirm_to_paste == FALSE) ||
			     ( ! confirm_to_paste_form_clipboard(SELECTION_CLIPBOARD, win_data, page_data)))
				vte_terminal_paste_clipboard(VTE_TERMINAL(win_data->current_vte));
			break;
		}
		case KEY_COPY_PRIMARY:
			vte_terminal_copy_primary(VTE_TERMINAL(win_data->current_vte));
			break;
		case KEY_PASTE_PRIMARY:
		{
			if (win_data->confirm_to_paste)
				return confirm_to_paste_form_clipboard(SELECTION_PRIMARY, win_data, page_data);
			else
				return FALSE;
			break;
		}
		case KEY_INCREASE_FONT_SIZE:
			set_vte_font(NULL, FONT_INCREASE);
			break;
		case KEY_DECREASE_FONT_SIZE:
			set_vte_font(NULL, FONT_DECREASE);
			break;
		case KEY_RESET_FONT_SIZE:
			set_vte_font(NULL, FONT_RESET);
			break;
		case KEY_MAX_WINDOW:
		{
			switch (win_data->window_status)
			{
				case WINDOW_NORMAL:
					win_data->window_status = WINDOW_MAX_WINDOW;
					gtk_window_fullscreen(GTK_WINDOW(win_data->window));
					break;
				case WINDOW_MAX_WINDOW:
					win_data->window_status = WINDOW_NORMAL;
					gtk_window_unfullscreen(GTK_WINDOW(win_data->window));
					break;
				case WINDOW_MAX_WINDOW_TO_FULL_SCREEN:
				case WINDOW_FULL_SCREEN:
					win_data->window_status = WINDOW_MAX_WINDOW;
					show_or_hide_tabs_bar_and_scroll_bar(win_data);
					break;
				case WINDOW_RESIZING_TO_NORMAL:
					break;
				default:
#ifdef FATAL
					print_switch_out_of_range_error_dialog("deal_key_press", "win_data->window_status", win_data->window_status);
#endif
					break;

			}
			break;
		}
		case KEY_FULL_SCREEN:
		{
			switch (win_data->window_status)
			{
				case WINDOW_NORMAL:
					save_vte_geometry(win_data);
					// fall through
				case WINDOW_START_WITH_FULL_SCREEN:
				case WINDOW_APPLY_PROFILE_FULL_SCREEN:
				{
					gboolean idle = (win_data->window_status==WINDOW_APPLY_PROFILE_FULL_SCREEN);
					if ((win_data->window_status==WINDOW_NORMAL) ||
					    (win_data->window_status==WINDOW_START_WITH_FULL_SCREEN))
						win_data->window_status = WINDOW_FULL_SCREEN;
					show_or_hide_tabs_bar_and_scroll_bar(win_data);
					if (idle)
						g_idle_add((GSourceFunc)idle_gtk_window_fullscreen, win_data);
					else
						gtk_window_fullscreen(GTK_WINDOW(win_data->window));
					break;
				}
				case WINDOW_MAX_WINDOW:
					win_data->window_status = WINDOW_MAX_WINDOW_TO_FULL_SCREEN;
					show_or_hide_tabs_bar_and_scroll_bar(win_data);
					break;
				case WINDOW_MAX_WINDOW_TO_FULL_SCREEN:
					win_data->window_status = WINDOW_MAX_WINDOW;
					show_or_hide_tabs_bar_and_scroll_bar(win_data);
					break;
				case WINDOW_FULL_SCREEN:
				case WINDOW_APPLY_PROFILE_NORMAL:
					gtk_window_unfullscreen(GTK_WINDOW(win_data->window));
					if (win_data->window_status==WINDOW_FULL_SCREEN)
						win_data->window_status = WINDOW_RESIZING_TO_NORMAL;
					g_idle_add((GSourceFunc)idle_show_or_hide_tabs_bar_and_scroll_bar, win_data);
					break;
				default:
					break;
			}
			break;
		}
#  ifndef SCROLL_LINE
		case KEY_SCROLL_UP:
#    ifdef SAFEMODE
			if (page_data==NULL) return FALSE;
#    endif
			gtk_test_widget_click(page_data->vte, 4, 0);
			break;
		case KEY_SCROLL_DOWN:
#    ifdef SAFEMODE
			if (page_data==NULL) return FALSE;
#    endif
			gtk_test_widget_click(page_data->vte, 5, 0);
			break;
#  else
		case KEY_SCROLL_UP:
		case KEY_SCROLL_DOWN:
#  endif
		case KEY_SCROLL_UP_1_LINE:
		case KEY_SCROLL_DOWN_1_LINE:
		{
#  ifdef SAFEMODE
			if (page_data==NULL) return FALSE;
#  endif
			gdouble value = gtk_adjustment_get_value(page_data->adjustment);
			switch (type)
			{
				case KEY_SCROLL_UP_1_LINE:
					value --;
					break;
				case KEY_SCROLL_DOWN_1_LINE:
					value ++;
					break;
#  ifdef SCROLL_LINE
				case KEY_SCROLL_UP:
					value -= SCROLL_LINE;
					break;
				case KEY_SCROLL_DOWN:
					value += SCROLL_LINE;
					break;
#  endif
				default:
					break;
			}
			value = CLAMP(value, 0,
				      gtk_adjustment_get_upper (page_data->adjustment) -
				      gtk_adjustment_get_page_increment(page_data->adjustment));
			gtk_adjustment_set_value(page_data->adjustment, value);
			break;
		}
		case KEY_CLEAN_SCROLLBACK_LINES:
			clean_scrollback_lines(NULL, win_data);
			break;
		case KEY_SPLIT_RIGHT:
			split_page(win_data, page_data, GTK_ORIENTATION_HORIZONTAL);
			break;
		case KEY_SPLIT_DOWN:
			split_page(win_data, page_data, GTK_ORIENTATION_VERTICAL);
			break;
		case KEY_NEXT_PANE:
			focus_next_pane(win_data);
			break;
		case KEY_CLOSE_PANE:
			close_page(win_data->current_vte, CLOSE_WITH_KEY_STRIKE);
			break;
		case KEY_DISABLE_URL_L:
		case KEY_DISABLE_URL_R:
			if (win_data->disable_url_when_ctrl_pressed)
				clean_hyperlink(win_data, page_data);
			break;
#ifdef FATAL
		case KEY_DUMP_DATA:
#ifdef SAFEMODE
			if (page_data==NULL) return FALSE;
#endif
			dump_data(win_data, page_data);
			break;
		default:
#ifdef FATAL
			print_switch_out_of_range_error_dialog("deal_key_press", "type", type);
#endif
			break;
#endif
	}

	return TRUE;
}

gboolean window_key_release(GtkWidget *window, GdkEventKey *event, struct Window *win_data)
{
#ifdef FULL
	if (event)
		g_debug("! Launch window_key_release() with key = %X (%s), state = %X, win_data = %p",
			 event->keyval, gdk_keyval_name(event->keyval), event->state, win_data);
#endif
#ifdef SAFEMODE
	if ((win_data==NULL) || (event==NULL)) return FALSE;
#endif
	if ((win_data->disable_url_when_ctrl_pressed == FALSE) || (win_data->enable_key_binding == FALSE) || (win_data->keep_vte_size)) return FALSE;

	// don't check if only shift key pressed!
	// FIXME: GDK_asciitilde = 0x7e, it is for some keys like <F3> only.
	if ((event->state & SHIFT_ONLY_MASK) || (event->keyval > GDK_KEY_asciitilde))
	{
		gint mods = event->state | DUD_MASK;

		if (((mods==(win_data->user_keys[KEY_DISABLE_URL_L].mods|GDK_CONTROL_MASK)) && (event->keyval==win_data->user_keys[KEY_DISABLE_URL_L].key)) ||
		    ((mods==(win_data->user_keys[KEY_DISABLE_URL_R].mods|GDK_CONTROL_MASK)) && (event->keyval==win_data->user_keys[KEY_DISABLE_URL_R].key)))
		{
			struct Page *page_data = get_page_data_from_vte(win_data->current_vte, win_data, -1);
			if (! page_data->match_regex_setted)
				set_hyperlink(win_data, page_data);
		}
	}
	return FALSE;
}

gboolean window_get_focus(GtkWidget *window, GdkEventFocus *event, struct Window *win_data)
{
#ifdef DETAIL
	g_debug("! Launch window_get_focus() with window =%p, win_data = %p", window, win_data);
#endif
#ifdef SAFEMODE
	if (win_data==NULL) return FALSE;
#endif

	// update current_vte when window_get_focus!
	win_data->lost_focus = FALSE;

	// And, update the current_vte info
	active_window = window;
	menu_active_window = window;
	last_active_window = window;
	setlocale(LC_MESSAGES, win_data->runtime_LC_MESSAGES);

	dim_window(win_data, 0);
	dim_vte_text(win_data, NULL, 0);
	set_urgent_bell(NULL, win_data);
	menu_activated = FALSE;
	return FALSE;
}

gboolean window_lost_focus(GtkWidget *window, GdkEventFocus *event, struct Window *win_data)
{
#ifdef DETAIL
	g_debug("! Launch window_lost_focus() with window =%p, win_data = %p", window, win_data);
#endif
#ifdef SAFEMODE
	if (win_data==NULL) return FALSE;
#endif

	if (win_data->current_vte == NULL) return FALSE;

	if (win_data->page_shows_window_title &&
	    (vte_terminal_get_window_title(VTE_TERMINAL(win_data->current_vte))!=NULL))
	{
		struct Page *page_data = get_page_data_from_vte(win_data->current_vte, win_data, -1);
#ifdef SAFEMODE
		if (page_data)
		{
#endif
			if (win_data->page_shows_current_cmdline)
				win_data->window_title_tpgid = page_data->displayed_tpgid;

			if (win_data->page_shows_current_dir)
			{
				g_free(page_data->window_title_pwd);
				page_data->window_title_pwd = get_tab_name_with_current_dir(page_data->current_tpgid);
			}
#ifdef SAFEMODE
		}
#endif
	}
	win_data->lost_focus = TRUE;

	dim_window(win_data, 1);

	dim_vte_text(win_data, NULL, 1);
	set_urgent_bell(NULL, win_data);
	active_window = NULL;
	return FALSE;
}

void window_style_set(GtkWidget *window, GtkStyle *previous_style, struct Window *win_data)
{
#ifdef DETAIL
	g_debug("! Launch window_style_set() with window =%p, win_data = %p", window, win_data);
#endif
#ifdef SAFEMODE
	if (win_data==NULL) return;
#endif
	if (win_data->hints_type != HINTS_SKIP_ONCE)
	{
#  ifdef GEOMETRY
		fprintf(stderr, "\033[1;%dm!! window_style_set(win_data %p): Calling keep_gtk3_window_size() with hints_type = %d\n",
			ANSI_COLOR_MAGENTA, win_data, win_data->hints_type);
#  endif
		win_data->resize_type = GEOMETRY_AUTOMATIC;
		keep_gtk3_window_size(win_data, FALSE);
	}
	else
	{
#  ifdef GEOMETRY
		fprintf(stderr, "\033[1;%dm!! window_style_set(win_data %p): Calling keep_gtk3_window_size() with hints_type = %d: DON'T WORK!!\n",
			ANSI_COLOR_RED, win_data, win_data->hints_type);
#  endif
	}
}

void window_size_allocate(GtkWidget *window, GtkAllocation *allocation, struct Window *win_data)
{
#  ifdef DETAIL
	g_debug("! Launch window_size_allocate() with window =%p, win_data = %p", window, win_data);
#  endif
#  ifdef GEOMETRY
	GtkRequisition window_requisition;
	gtk_window_get_size(GTK_WINDOW(window), &window_requisition.width, &window_requisition.height);
	gint ansi_color = ANSI_COLOR_CYAN;
	if ((window_requisition.width < 408) || (window_requisition.height < 239))
		ansi_color = ANSI_COLOR_RED;

	fprintf(stderr, "\033[1;%dm!! window_size_allocate(win_data %p): "
			"The final window size (for %p) is Requisition: %d x %d (Allocation: %d x %d)\033[0m\n",
		ansi_color, win_data, window, window_requisition.width, window_requisition.height, allocation->width, allocation->height);
	widget_size_allocate (window, allocation, "window");
#  endif
}

// dim_window = 0: dim the window
// dim_window = 1: light up the window
// dim_window = 2: auto detect
void dim_window(struct Window *win_data, gint dim_window)
{
#ifdef DETAIL
	g_debug("! Launch dim_window() with win_data = %p, dim_window = %d", win_data, dim_window);
#endif
#ifdef SAFEMODE
	if (win_data==NULL) return;
#endif

	// win_data->dim_window <- record if "[ ] Dim the window when inactive" is clicked.

	// dim = TRUE: dim the window
	// dim = FALSE: light up the window
	gint dim = FALSE;

	if (dim_window==2)
	{
		if (win_data->dim_window)
			dim = win_data->dim_window_expect;
		else
			dim = FALSE;
	}
	else
	{
		win_data->dim_window_expect = FALSE;
		if (dim_window)
		{
			// Trying to check if we should dim the window
			if ((! menu_activated) && (dialog_activated==0) && (win_data->lost_focus))
			{
				win_data->dim_window_expect = TRUE;
				if (win_data->dim_window)
					dim = TRUE;
			}
		}
	}

	// for performance, if the window was dimmed already, don't dim it again.
	if (win_data->window_is_inactivated != dim)
	{
		if (dim)
			set_window_opacity( NULL, 0, win_data->window_opacity_inactive, win_data);
		else
			set_window_opacity( NULL, 0, win_data->window_opacity, win_data);
		win_data->window_is_inactivated = dim;
	}
}

void clear_window(struct Window *win_data)
{
#ifdef DETAIL
	g_debug("! Launch clear_window() with win_data = %p!", win_data);
#endif
	if (win_data && (win_data->window))
	{
		gtk_widget_destroy (win_data->window);

		if (active_window==win_data->window)
			active_window = NULL;
		if (menu_active_window==win_data->window)
			menu_active_window = NULL;
		if (last_active_window==win_data->window)
			last_active_window = NULL;
	}
	win_data->window = NULL;
}

// reload=FALSE: free all datas
void destroy_window(struct Window *win_data)
{
#ifdef DETAIL
	g_debug("! Launch destroy_window() with win_data = %p!", win_data);
#endif
#ifdef SAFEMODE
	if (win_data==NULL) return;
#endif
	clear_window(win_data);

	if (win_data->urgent_bell_focus_in_event_id)
		stop_urgency_hint(NULL, NULL, win_data);
	if (win_data->window)
		gtk_widget_destroy(win_data->window);

	clear_win_data(win_data);
}

void clear_win_data(struct Window *win_data)
{
#ifdef DETAIL
	g_debug("! Launch clear_win_data() win_data = %p", win_data);
#endif
#ifdef SAFEMODE
	if (win_data==NULL) return;
#endif
	int i;

	g_free(win_data->environment);
	if (win_data->warned_locale_list) g_string_free(win_data->warned_locale_list, TRUE);
	g_free(win_data->runtime_encoding);
	g_free(win_data->default_encoding);
	g_free(win_data->default_locale);
	g_free(win_data->runtime_LC_MESSAGES);
	g_free(win_data->runtime_locale_list);
	g_free(win_data->locales_list);
	g_free(win_data->default_shell);
	g_free(win_data->VTE_CJK_WIDTH_STR);
	g_free(win_data->wmclass_name);
	g_free(win_data->wmclass_class);
	g_free(win_data->shell);
	g_free(win_data->home);
	// win_data->argv;
	// win_data->command;
	g_free(win_data->init_dir);
	g_free(win_data->geometry);
	g_free(win_data->profile);
	g_free(win_data->custom_window_title_str);
	for (i=0; i<KEYS; i++)
		g_free(win_data->user_keys[i].value);
	for (i=0; i<REGEX; i++)
		g_free(win_data->user_regex[i]);
	for (i=0; i<COMMAND; i++)
	{
		g_free(win_data->user_command[i].command);
		g_free(win_data->user_command[i].environ);
		g_strfreev(win_data->user_command[i].environments);
		g_free(win_data->user_command[i].locale);
		g_free(win_data->user_command[i].match_regex);
		g_free(win_data->user_command[i].match_regex_orig);
	}
	if (win_data->custom_tab_names_str) g_string_free(win_data->custom_tab_names_str, TRUE);
	g_strfreev(win_data->custom_tab_names_strs);

	for (i=0; i<PAGE_COLOR; i++)
		g_free(win_data->user_page_color[i]);
	g_free(win_data->page_name);
	g_free(win_data->page_names);
	g_strfreev(win_data->splited_page_names);
	g_free(win_data->default_font_name);
	g_free(win_data->restore_font_name);
	g_free(win_data->word_chars);
	g_free(win_data->executable_command_whitelist);
	g_strfreev(win_data->executable_command_whitelists);
	g_free(win_data->running_process_whitelist);
	g_strfreev(win_data->running_process_whitelists);
	g_free(win_data->pastable_text_editor_whitelist);
	g_strfreev(win_data->pastable_text_editor_whitelists);
	g_free(win_data->find_string);
	// win_data->error_data.string
	// win_data->error_data.encoding

	if (win_data->menu!=NULL)
		gtk_widget_destroy(win_data->menu);

	// directory can NOT be freed.
	// They are a pointer for win_data->argv.

//		// active_window != NULL: We may trying to find the activating vte
//		// It only happened run 'lilyterm -e xxx' in a lilyterm box
//		struct Window *win_data = (struct Window *)g_object_get_data(G_OBJECT(
//		// No activating window: It only happened run 'lilyterm -e xxx' outside lilyterm.

	g_free(win_data);

}

void notebook_page_added(GtkNotebook *notebook, GtkWidget *child, guint page_num, struct Window *win_data)
{
#ifdef DETAIL
	g_debug("! Launch notebook_page_added() with notebook = %p, page_num = %d, and win_data = %p",
		notebook, page_num, win_data);
#endif
#ifdef SAFEMODE
	if (win_data==NULL) return;
#endif
	struct Page *page_data = get_page_data_from_nth_page(win_data, page_num);
#ifdef SAFEMODE
	if (page_data==NULL) return;
#endif

	// FIXME: Calling remove_notebook_page() here
	// GtkNotebook may drag a page to itself,
	// So a GtkNotebook may be page_removed() -> page_added() with the same page
	// but the GtkNotebook may be destroyed after page_removed()
	// So that we should call page_removed() here, not using "page-removed" signal... -_-|||

	// page_data->window==win_data->window -> this page is drag to itself.
	if (page_data->window==win_data->window)
	{
		reorder_page_after_added_removed_page(win_data, page_num);
		return;
	}
	// page_data->window = NULL: it is launched by add_page(),
	// page_data->window != NULL: this page is dragged from another lilyterm window.
	else if (page_data->window)
	{
		struct Window *win_data_orig = (struct Window *)g_object_get_data(G_OBJECT(page_data->window),
										  "Win_Data");
#ifdef SAFEMODE
		if (win_data_orig==NULL) return;
#endif

		page_data->window = win_data->window;
		page_data->notebook = win_data->notebook;
		// apply the new win_data to this page
		apply_new_win_data_to_page(win_data_orig, win_data, page_data);
		remove_notebook_page (GTK_NOTEBOOK(win_data_orig->notebook),
				      NULL,
				      page_data->page_no,
				      win_data_orig,
				      FALSE);
	}
	else
	{
		page_data->window = win_data->window;
		page_data->notebook = win_data->notebook;

		gtk_notebook_set_tab_reorderable(GTK_NOTEBOOK(notebook), page_data->tab_box, TRUE);
		gtk_notebook_set_tab_detachable(GTK_NOTEBOOK(notebook), page_data->tab_box, TRUE);
		set_fill_tabs_bar(GTK_NOTEBOOK(notebook), win_data->fill_tabs_bar, page_data);

		// page_data->pid = 0 -> it is launched by add_page()
		if (page_data->pid)
		{
			// Trying to update page_data->tab_color
			monitor_cmdline(page_data);
		}
	}

	reorder_page_after_added_removed_page(win_data, page_num);

	// show the page bar if necessary

//		// It will done in update_page_name()
//		// while (win_data->keep_vte_size)

	hide_and_show_tabs_bar(win_data , win_data->show_tabs_bar);

	if (gtk_notebook_get_n_pages(GTK_NOTEBOOK(page_data->notebook))==1)
	{
#  ifdef GEOMETRY
		fprintf(stderr, "\033[1;37m!! notebook_page_added(win_data %p): call update_window_hint() for page_data = %p\033[0m\n",
			win_data, page_data);
#  endif
		update_window_hint(win_data, page_data);
	}
	else
		update_window_hint(win_data, page_data);
}

void show_close_button_on_tab(struct Window *win_data, struct Page *page_data)
{
#ifdef DETAIL
	g_debug("! Launch show_close_button_on_tab() with win_data = %p, page_data = %p!",  win_data, page_data);
#endif
#ifdef SAFEMODE
	if ((win_data==NULL) || (page_data==NULL) || (page_data->label_button==NULL)) return;
#endif
	if ((win_data->show_close_button_on_tab && (page_data->vte == win_data->current_vte)) ||
	    win_data->show_close_button_on_all_tabs)
		gtk_widget_show(page_data->label_button);
	else
		gtk_widget_hide(page_data->label_button);
}

// force_fill
void set_fill_tabs_bar(GtkNotebook *notebook, gboolean fill_tabs_bar, struct Page *page_data)
{
#ifdef DETAIL
	g_debug("! Launch set_fill_tabs_bar() with notebook = %p, fill_tabs_bar = %d, page_data = %p",
		notebook, fill_tabs_bar, page_data);
#endif
#ifdef SAFEMODE
	if ((notebook==NULL) || (page_data==NULL) || (page_data->tab_box==NULL)) return;
#endif
	GValue value = { 0, };
	g_value_init (&value, G_TYPE_BOOLEAN);
	g_value_set_boolean (&value, fill_tabs_bar);
	gtk_container_child_set_property (GTK_CONTAINER(notebook), page_data->tab_box,
					  (gchar*) "tab-expand", &value);
	gtk_container_child_set_property (GTK_CONTAINER(notebook), page_data->tab_box,
					  (gchar*) "tab-fill", &value);
	g_value_unset (&value);
}

void reorder_page_after_added_removed_page(struct Window *win_data, guint page_num)
{
#ifdef DETAIL
	g_debug("! Launch reorder_page_after_added_removed_page() with win_data = %p, page_num = %d",
		win_data, page_num);
#endif
#ifdef SAFEMODE
	if ((win_data==NULL) || (win_data->notebook==NULL)) return;
#endif
	win_data->adding_page = TRUE;
	reorder_page_number(GTK_NOTEBOOK(win_data->notebook), NULL, 0, win_data->window);
	win_data->adding_page = FALSE;

	gtk_notebook_set_current_page(GTK_NOTEBOOK(win_data->notebook), page_num);
	struct Page *page_data = get_page_data_from_nth_page(win_data, page_num);
#ifdef SAFEMODE
	if (page_data==NULL) return;
#endif
	gtk_window_set_focus(GTK_WINDOW(win_data->window), page_data->vte);
}

void remove_notebook_page(GtkNotebook *notebook, GtkWidget *child, guint page_num, struct Window *win_data, gboolean run_quit_gtk)
{
#ifdef DETAIL
	g_debug("! Launch remove_notebook_page() with notebook = %p, and win_data = %p, page_num = %d", notebook, win_data, page_num);
#endif
#ifdef SAFEMODE
	if (win_data==NULL) return;
#endif
	gint total_page;
	if (notebook)
		total_page = gtk_notebook_get_n_pages(GTK_NOTEBOOK(notebook));
	else
		total_page = 0;

	if (total_page)
	{
		struct Page *page_data = get_page_data_from_vte(win_data->current_vte, win_data, page_num);
#ifdef SAFEMODE
		if (page_data==NULL) return;
#endif
#  ifdef GEOMETRY
		fprintf(stderr, "\033[1;37m!! remove_notebook_page(): call update_window_hint() for pate_data = %p\033[0m\n", page_data);
#  endif
		update_window_hint(win_data, page_data);

		if (total_page == 1 && (!win_data->kill_color_demo_vte))
		{
			// hide the page bar
			// we need to set the hints, or the window size may be incorrect.

			g_idle_add((GSourceFunc)idle_hide_and_show_tabs_bar, win_data);
			if (! compare_strings(page_data->font_name, win_data->restore_font_name, TRUE))
			{
				win_data->hints_type = HINTS_FONT_BASE;
#  ifdef GEOMETRY
				fprintf(stderr, "\033[1;%dm!! remove_notebook_page(win_data %p): set win_data->hints_type = %d !!\033[0m\n",
					ANSI_COLOR_BLUE, win_data, win_data->hints_type);
#  endif
			}
		}
		reorder_page_number(GTK_NOTEBOOK(notebook), NULL, 0, win_data->window);
	}
	// if it is the last page, close window!
	else
	{
		window_list = g_list_remove (window_list, win_data);
		if (window_list == NULL && (dialog_activated==0))
		{
#ifdef DETAIL
			g_debug("+ It is the last page, exit lilyterm!");
#endif
			if (run_quit_gtk)
			{
				// done in gtk_quit_add
				quit_gtk();
#ifdef DEBUG
				g_message("%s had been closed normally!", PACKAGE);
#endif
			}
			else
				exit (1);
		}
		else
			destroy_window(win_data);
	}
}

GtkNotebook *create_window (GtkNotebook *notebook, GtkWidget *page, gint x, gint y,
			    struct Window *win_data)
{
#ifdef DETAIL
	if (win_data)
		g_debug("! Launch create_window() with notebook = %p, win_data = %p, VTE_CJK_WIDTH_STR = %s",
			notebook, win_data, win_data->VTE_CJK_WIDTH_STR);
	else
		g_debug("! Launch create_window() with notebook = %p, win_data = %p",
			notebook, win_data);
#endif
#ifdef SAFEMODE
	if ((win_data==NULL) || (win_data->current_vte==NULL)) return NULL;
#endif
	struct Page *page_data = get_page_data_from_vte(win_data->current_vte, win_data, -1);
#ifdef SAFEMODE
	if (page_data==NULL) return NULL;
#endif
	// we set the encoding=NULL here,
	// because new_window() with page_data != NULL will not call add_page()
	//GtkNotebook *new_window(int argc,
	//			  char *argv[],
	//			  gchar *shell,
	//			  gchar *environment,
	//			  gchar *locale_list,
	//			  gchar *PWD,
	//			  gchar *HOME,
	//			  gchar *VTE_CJK_WIDTH_STR,
	//			  gboolean VTE_CJK_WIDTH_STR_overwrite_profile,
	//			  gchar *wmclass_name,
	//			  gchar *wmclass_class,
	//			  gchar *user_environ,
	//			  gchar *encoding,
	//			  gboolean encoding_overwrite_profile,
	//			  gchar *lc_messages,
	//			  struct Window *win_data_orig,
	//			  struct Page *page_data_orig)

	// notebook==NULL: open a new window with <Ctrl><N>
	return new_window(0,
			  NULL,
			  win_data->shell,
			  win_data->environment,
			  win_data->runtime_locale_list,
			  page_data->pwd,
			  win_data->home,
			  win_data->VTE_CJK_WIDTH_STR,
			  TRUE,
			  win_data->wmclass_name,
			  win_data->wmclass_class,
			  NULL,
			  win_data->runtime_encoding,
			  TRUE,
			  win_data->runtime_LC_MESSAGES,
			  win_data,
			  (notebook==NULL)? NULL :page_data);
}

void keep_gtk3_window_size(struct Window *win_data, gboolean idle)
{
#  ifdef DETAIL
	g_debug("! Launch keep_gtk3_window_size() with win_data = %p", win_data);
#  endif
#  ifdef SAFEMODE
	if (win_data==NULL) return;
#  endif
#  ifdef GEOMETRY
	fprintf(stderr, "\033[1;%dm** keep_gtk3_window_size(): win_data->window_status = %d, win_data->hints_type = %d\033[0m\n",
		ANSI_COLOR_MAGENTA, win_data->window_status, win_data->hints_type);
#  endif
	if ((win_data->window_status != WINDOW_NORMAL) || (win_data->current_vte==NULL)) return;
	// The window keeps the size of the current vte in columns and rows.
	// That means nothing for a split tab: leave the window alone.
	if (page_is_split((struct Page *)g_object_get_data(G_OBJECT(win_data->current_vte), "Page_Data"))) return;

	switch (win_data->hints_type)
	{
		case HINTS_FONT_BASE:
		{
			if (win_data->resize_type == GEOMETRY_AUTOMATIC)
			{
				win_data->geometry_width = vte_terminal_get_column_count(VTE_TERMINAL(win_data->current_vte));
				win_data->geometry_height = vte_terminal_get_row_count(VTE_TERMINAL(win_data->current_vte));
			}
#  ifdef GEOMETRY
			gint ansi_color = ANSI_COLOR_MAGENTA;
			if ((win_data->geometry_width<40) || (win_data->geometry_height<12))
				ansi_color = ANSI_COLOR_RED;
			fprintf(stderr, "\033[1;%dm** keep_gtk3_window_size(HINTS_FONT_BASE)(win_data %p, resize_type = %d): "
				"final vte size = %ld x %ld (font: %ld x %ld)\033[0m\n",
				ansi_color, win_data, win_data->resize_type, win_data->geometry_width, win_data->geometry_height,
				vte_terminal_get_char_width(VTE_TERMINAL(win_data->current_vte)),
				vte_terminal_get_char_height(VTE_TERMINAL(win_data->current_vte)));
#  endif
			break;
		}
		case HINTS_NONE:
		{
			// find the current vte size
			GtkAllocation vte_size = {0};
			gtk_widget_get_allocation(win_data->current_vte, &vte_size);
			GtkBorder padding;
			get_vte_padding(win_data->current_vte, &padding);
#  ifdef GEOMETRY
			gint ansi_color = ANSI_COLOR_MAGENTA;
			if ((vte_size.width==0) || (vte_size.height==0) || (vte_size.width< 200) || (vte_size.height<239))
				ansi_color = ANSI_COLOR_RED;
			fprintf(stderr, "\033[1;%dm** keep_gtk3_window_size(HINTS_NONE)(win_data %p, current_vte %p, resize_type = %d):  "
				"final vte size = %ld x %ld (%d x %d) (%ld x %ld) "
				"(font: %ld x %ld) (border: L %d, R %d, T %d, B %d)\033[0m\n",
				ansi_color, win_data, win_data->current_vte, win_data->resize_type,
				win_data->geometry_width, win_data->geometry_height, vte_size.width, vte_size.height,
				vte_terminal_get_column_count(VTE_TERMINAL(win_data->current_vte)),
				vte_terminal_get_row_count(VTE_TERMINAL(win_data->current_vte)),
				vte_terminal_get_char_width(VTE_TERMINAL(win_data->current_vte)),
				vte_terminal_get_char_height(VTE_TERMINAL(win_data->current_vte)),
				padding.left, padding.right, padding.top, padding.bottom);
#  endif
			if (win_data->resize_type == GEOMETRY_AUTOMATIC)
			{
				win_data->geometry_width = vte_size.width - padding.left - padding.right;
				win_data->geometry_height = vte_size.height - padding.top - padding.bottom;
			}
			break;
		}
		case HINTS_SKIP_ONCE:
			return;
	}
	// Dirty Hack: column=1 and row=1 when vte is initing...
	if (!((win_data->geometry_width < 0) && (win_data->geometry_height < 0)))
	{
		if (idle)
			g_idle_add((GSourceFunc)idle_to_resize_window, win_data);
		else
			idle_to_resize_window(win_data);
	}
#  ifdef GEOMETRY
	else
		fprintf(stderr, "\033[1;31m** keep_gtk3_window_size(): resize failed with win_data->hints_type = %d, column = %ld, row = %ld !!\033[0m\n",
			win_data->hints_type, win_data->geometry_width, win_data->geometry_height);
#  endif
}

void resize_to_exist_widget(struct Window *win_data)
{
#  ifdef DETAIL
	g_debug("! Launch resize_to_exist_widget() with win_data = %p", win_data);
#  endif
#  ifdef SAFEMODE
	if (win_data==NULL) return;
#  endif
	GtkWidget *widget = win_data->notebook;
	gboolean show_tabs_bar = get_hide_or_show_tabs_bar(win_data, win_data->show_tabs_bar);
	if (show_tabs_bar == FALSE)
	{
		// find the current vte size
#  ifdef SAFEMODE
		if (win_data->current_vte==NULL) return;
#  endif
		struct Page *page_data = get_page_data_from_vte(win_data->current_vte, win_data, -1);
#  ifdef SAFEMODE
		if (page_data==NULL) return;
#  endif
			widget = page_data->tab_box;
	}

	GtkAllocation allocation = {0};
	gtk_widget_get_allocation(widget, &allocation);

	gtk_window_resize (GTK_WINDOW(win_data->window), allocation.width, allocation.height);
#  ifdef GEOMETRY
	fprintf(stderr, "\033[1;%dm!! resize_to_exist_widget(win_data %p, show_tabs_bar = %d): resize window size to %d x %d!!\033[0m\n",
		ANSI_COLOR_YELLOW, win_data, show_tabs_bar, allocation.width, allocation.height);
#  endif
}

void save_vte_geometry(struct Window *win_data)
{
#  ifdef DETAIL
	g_debug("! Launch save_vte_geometry() with win_data = %p", win_data);
#  endif
#  ifdef SAFEMODE
	if ((win_data==NULL) || (win_data->notebook==NULL)) return;
#  endif

	if (win_data->hints_type==HINTS_NONE)
	{
		GtkAllocation allocation = {0};
		gtk_widget_get_allocation(win_data->current_vte, &allocation);
		win_data->geometry_width = allocation.width;
		win_data->geometry_height = allocation.height;
	}
	else
	{
		win_data->geometry_width = vte_terminal_get_column_count(VTE_TERMINAL(win_data->current_vte));
		win_data->geometry_height = vte_terminal_get_row_count(VTE_TERMINAL(win_data->current_vte));
	}
#  ifdef GEOMETRY
	fprintf(stderr, "\033[1;35m!! save_vte_geometry(): set win_data->geometry_width = %ld, win_data->geometry_height = %ld\033[0m\n",
		win_data->geometry_width, win_data->geometry_height);
#  endif
}

gboolean idle_show_or_hide_tabs_bar_and_scroll_bar(struct Window *win_data)
{
	if (check_if_win_data_is_still_alive(win_data)) show_or_hide_tabs_bar_and_scroll_bar(win_data);
	return FALSE;
}

gboolean idle_gtk_window_fullscreen(struct Window *win_data)
{
	if (check_if_win_data_is_still_alive(win_data)) gtk_window_fullscreen(GTK_WINDOW(win_data->window));
	return FALSE;
}

gboolean show_or_hide_tabs_bar_and_scroll_bar(struct Window *win_data)
{
#  ifdef DETAIL
	g_debug("! Launch show_or_hide_tabs_bar_and_scroll_bar() with  win_data = %p", win_data);
#  endif
#  ifdef SAFEMODE
	if (win_data==NULL) return FALSE;
#  endif
	hide_and_show_tabs_bar(win_data, win_data->show_tabs_bar);
	fullscreen_show_hide_scroll_bar(win_data);

	switch (win_data->window_status)
	{
		case WINDOW_NORMAL:
		case WINDOW_MAX_WINDOW:
			window_resizable(win_data->window, win_data->current_vte, win_data->hints_type);
			break;
		case WINDOW_RESIZING_TO_NORMAL:
			window_resizable(win_data->window, win_data->current_vte, win_data->hints_type);
			win_data->window_status = WINDOW_NORMAL;
			break;
		case WINDOW_MAX_WINDOW_TO_FULL_SCREEN:
		case WINDOW_FULL_SCREEN:
		case WINDOW_APPLY_PROFILE_NORMAL:
		case WINDOW_APPLY_PROFILE_FULL_SCREEN:
			break;
		default:
#  ifdef FATAL
			print_switch_out_of_range_error_dialog("show_or_hide_tabs_bar_and_scroll_bar",
							       "win_data->window_status", win_data->window_status);
#  endif
			break;
	}
	return FALSE;
}

gboolean idle_to_resize_window(struct Window *win_data)
{
#  ifdef DETAIL
	g_debug("! Launch idle_to_resize_window() with win_data = %p", win_data);
#  endif
	if (check_if_win_data_is_still_alive(win_data))
		// FIXME: the GTK3_GEOMETRY_METHOD need rewrite!!
		return FALSE;
#  ifdef GEOMETRY
	fprintf(stderr, "\033[1;%dm** idle_to_resize_window(): resize with hints_type = %d, column = %ld, row = %ld !!\033[0m\n",
		ANSI_COLOR_MAGENTA, win_data->hints_type, win_data->geometry_width, win_data->geometry_height);
#  endif
	return FALSE;
}

gboolean idle_set_vte_font_to_selected(struct Window *win_data)
{
	if (check_if_win_data_is_still_alive(win_data)) set_vte_font(NULL, FONT_SET_TO_SELECTED);
	return FALSE;
}

gboolean idle_hide_and_show_tabs_bar(struct Window *win_data)
{
#ifdef DETAIL
	g_debug("! Launch idle_hide_and_show_tabs_bar() with win_data = %p", win_data);
#endif
	if (check_if_win_data_is_still_alive(win_data)) hide_and_show_tabs_bar(win_data, win_data->show_tabs_bar);
	return FALSE;
}

#ifdef FATAL
void dump_data (struct Window *win_data, struct Page *page_data)
{
#ifdef SAFEMODE
	if ((win_data==NULL) || (page_data==NULL)) return;
#endif
	gint i, j;

// ---- win_data ---- //

	g_debug("- win_data->environment = %s", win_data->environment);
#ifdef SAFEMODE
	if (win_data->warned_locale_list)
#endif
		g_debug("- win_data->warned_locale_list->str = %s", win_data->warned_locale_list->str);
	g_debug("- win_data->runtime_encoding = %s", win_data->runtime_encoding);
	g_debug("- win_data->default_encoding = %s", win_data->default_encoding);
	g_debug("- win_data->runtime_locale_list = %s", win_data->runtime_locale_list);
	g_debug("- win_data->locales_list = %s", win_data->locales_list);
	g_debug("- win_data->default_shell = %s", win_data->default_shell);
	g_debug("- win_data->VTE_CJK_WIDTH = %d", win_data->VTE_CJK_WIDTH);
	g_debug("- win_data->VTE_CJK_WIDTH_STR = %s", win_data->VTE_CJK_WIDTH_STR);
	g_debug("- win_data->wmclass_name = %s", win_data->wmclass_name);
	g_debug("- win_data->wmclass_class = %s", win_data->wmclass_class);
	g_debug("- win_data->shell = %s", win_data->shell);
	g_debug("- win_data->home = %s", win_data->home);
	g_debug("- win_data->argc = %d", win_data->argc);
	print_array("win_data->argv", win_data->argv);
	g_debug("- win_data->command = %s", win_data->command);
	g_debug("- win_data->hold = %d", win_data->hold);
	g_debug("- win_data->init_tab_number = %d", win_data->init_tab_number);
	g_debug("- win_data->login_shell = %d", win_data->login_shell);
	g_debug("- win_data->utmp = %d", win_data->utmp);
	g_debug("- win_data->init_dir = %s", win_data->init_dir);
	g_debug("- win_data->geometry = %s", win_data->geometry);
	g_debug("- win_data->subitem_new_window_from_list = %p", win_data->subitem_new_window_from_list);
	g_debug("- win_data->menuitem_new_window_from_list = %p", win_data->menuitem_new_window_from_list);
	g_debug("- win_data->subitem_load_profile_from_list = %p", win_data->subitem_load_profile_from_list);
	g_debug("- win_data->menuitem_load_profile_from_list = %p", win_data->menuitem_load_profile_from_list);
	g_debug("- win_data->use_custom_profile = %d", win_data->use_custom_profile);
	g_debug("- win_data->profile = %s", win_data->profile);
	g_debug("- win_data->specified_profile = %s", win_data->specified_profile);
	g_debug("- win_data->profile_dir_modtime = %ld", win_data->profile_dir_modtime);
	g_debug("- win_data->menuitem_auto_save = %p", win_data->menuitem_auto_save);
	g_debug("- win_data->auto_save = %d", win_data->auto_save);
	g_debug("- win_data->show_tabs_bar = %d", win_data->show_tabs_bar);
	g_debug("- win_data->window_status = %d", win_data->window_status);
	g_debug("- win_data->window = %p", win_data->window);
	g_debug("- win_data->notebook = %p", win_data->notebook);
	g_debug("- win_data->show_close_button_on_tab = %d", win_data->show_close_button_on_tab);
	g_debug("- win_data->show_close_button_on_all_tabs = %d", win_data->show_close_button_on_all_tabs);
	g_debug("- win_data->current_vte = %p", win_data->current_vte);
	g_debug("- win_data->window_title_shows_current_page = %d", win_data->window_title_shows_current_page);
	g_debug("- win_data->window_title_append_package_name = %d", win_data->window_title_append_package_name);
	g_debug("- win_data->custom_window_title_str = %s", win_data->custom_window_title_str);
	if (win_data->custom_tab_names_str)
		g_debug("- win_data->win_data->custom_tab_names_str = %s", win_data->custom_tab_names_str->str);
	print_array("win_data->custom_tab_names_strs", win_data->custom_tab_names_strs);
	g_debug("- win_data->window_title_tpgid = %d", win_data->window_title_tpgid);
	g_debug("- win_data->use_rgba = %d", win_data->use_rgba);
	g_debug("- win_data->use_rgba_orig = %d", win_data->use_rgba_orig);
	g_debug("- win_data->transparent_window = %d", win_data->transparent_window);
	g_debug("- win_data->window_opacity = %1.3f", win_data->window_opacity);
	g_debug("- win_data->dim_window = %d", win_data->dim_window);
	g_debug("- win_data->transparent_window_inactive = %d", win_data->transparent_window_inactive);
	g_debug("- win_data->window_opacity_inactive = %1.3f", win_data->window_opacity_inactive);
	g_debug("- win_data->window_is_inactivated = %d", win_data->window_is_inactivated);
	g_debug("- win_data->dim_window_expect = %d", win_data->dim_window_expect);
	g_debug("- win_data->menuitem_dim_window = %p", win_data->menuitem_dim_window);
	g_debug("- win_data->enable_key_binding = %d", win_data->enable_key_binding);
	for (i=0; i<KEYS; i++)
	{
		g_debug("- win_data->user_keys[%d].value = %s", i, win_data->user_keys[i].value);
		g_debug("- win_data->user_keys[%d].key = 0x%x", i, win_data->user_keys[i].key);
		g_debug("- win_data->user_keys[%d].mods = 0x%x", i, win_data->user_keys[i].mods);
	}
	g_debug("- win_data->hints_type = %d", win_data->hints_type);
	g_debug("- win_data->resize_type = %d", win_data->resize_type);
	g_debug("- win_data->geometry_width = %ld", win_data->geometry_width);
	g_debug("- win_data->geometry_height = %ld", win_data->geometry_height);
	g_debug("- win_data->lost_focus = %d", win_data->lost_focus);
	g_debug("- win_data->menu = %p", win_data->menu);
	g_debug("- win_data->menu_activated = %d", win_data->menu_activated);
	g_debug("- win_data->encoding_sub_menu = %p", win_data->encoding_sub_menu);
	g_debug("- win_data->default_menuitem_encoding = %p", win_data->default_menuitem_encoding);
	if (win_data->default_menuitem_encoding)
		g_debug("- win_data->default_encoding_str = %s", gtk_widget_get_name (win_data->default_menuitem_encoding));
	g_debug("- win_data->menuitem_trans_win = %p", win_data->menuitem_trans_win);
	g_debug("- win_data->menuitem_trans_bg = %p", win_data->menuitem_trans_bg);
	g_debug("- win_data->show_color_selection_menu = %d", win_data->show_color_selection_menu);
	g_debug("- win_data->show_resize_menu = %d", win_data->show_resize_menu);
	g_debug("- win_data->font_resize_ratio = %1.3f", win_data->font_resize_ratio);
	g_debug("- win_data->window_resize_ratio = %1.3f", win_data->window_resize_ratio);
	g_debug("- win_data->show_background_menu = %d", win_data->show_background_menu);
	g_debug("- win_data->show_exit_menu = %d", win_data->show_exit_menu);
	g_debug("- win_data->show_change_page_name_menu = %d", win_data->show_change_page_name_menu);
	g_debug("- win_data->enable_hyperlink = %d", win_data->enable_hyperlink);
	for (i=0; i<REGEX; i++)
		g_debug("- win_data->user_regex[%d] = %s", i, win_data->user_regex[i]);
	for (i=0; i<COMMAND; i++)
	{
		g_debug("- win_data->user_command[%d].command = %s", i, win_data->user_command[i].command);
		g_debug("- win_data->user_command[%d].method = %d", i, win_data->user_command[i].method);
		g_debug("- win_data->user_command[%d].environ = %s", i, win_data->user_command[i].environ);
		gchar *temp_str = g_strdup_printf("- win_data->user_command[%d].environments", i);
		g_free(temp_str);
		g_debug("- win_data->user_command[%d].VTE_CJK_WIDTH = %d",
			i,
			win_data->user_command[i].VTE_CJK_WIDTH);
		g_debug("- win_data->user_command[%d].locale = %s", i, win_data->user_command[i].locale);
		g_debug("- win_data->user_command[%d].match_regex = %s", i, win_data->user_command[i].match_regex);
		g_debug("- win_data->user_command[%d].match_regex_orig = %s", i, win_data->user_command[i].match_regex_orig);
	}
	g_debug("- win_data->menuitem_copy_url = %p", win_data->menuitem_copy_url);
	if (win_data->menuitem_copy_url)
		g_debug("- win_data->menuitem_copy_url->name = %s", gtk_widget_get_name (win_data->menuitem_copy_url));

	g_debug("- win_data->menuitem_dim_text = %p", win_data->menuitem_dim_text);
	g_debug("- win_data->menuitem_cursor_blinks = %p", win_data->menuitem_cursor_blinks);
	g_debug("- win_data->menuitem_allow_bold_text = %p", win_data->menuitem_allow_bold_text);
	g_debug("- win_data->menuitem_open_url_with_ctrl_pressed = %p", win_data->menuitem_open_url_with_ctrl_pressed);
	g_debug("- win_data->menuitem_disable_url_when_ctrl_pressed = %p", win_data->menuitem_disable_url_when_ctrl_pressed);
	g_debug("- win_data->menuitem_audible_bell = %p", win_data->menuitem_audible_bell);
	g_debug("- win_data->menuitem_urgent_bell = %p", win_data->menuitem_urgent_bell);
	g_debug("- win_data->menuitem_show_tabs_bar = %p", win_data->menuitem_show_tabs_bar);
	g_debug("- win_data->menuitem_hide_tabs_bar = %p", win_data->menuitem_hide_tabs_bar);
	g_debug("- win_data->menuitem_hide_scroll_bar = %p", win_data->menuitem_hide_scroll_bar);
	g_debug("- win_data->show_copy_paste_menu = %d", win_data->show_copy_paste_menu);
	g_debug("- win_data->embedded_copy_paste_menu = %d", win_data->embedded_copy_paste_menu);
	g_debug("- win_data->menuitem_copy = %p", win_data->menuitem_copy);
	g_debug("- win_data->menuitem_paste = %p", win_data->menuitem_paste);
	g_debug("- win_data->menuitem_clipboard = %p", win_data->menuitem_clipboard);
	g_debug("- win_data->menuitem_primary = %p", win_data->menuitem_primary);
	g_debug("- win_data->custom_cursor_color = %d", win_data->custom_cursor_color);
	print_color(-1, "win_data->cursor_color", win_data->cursor_color);
	for (i=0; i<THEME; i++)
	{
		for (j=0; j<COLOR; j++)
		{
			gchar *temp_str = g_strdup_printf("win_data->custom_color_theme[%d].color[%02d]", i, j);
			print_color(-1, temp_str, win_data->custom_color_theme[i].color[j]);
			g_free(temp_str);
		}
	}
	g_debug("- win_data->invert_color = %d", win_data->invert_color);
	g_debug("- win_data->menuitem_invert_color = %p", win_data->menuitem_invert_color);
	g_debug("- win_data->have_custom_color = %d", win_data->have_custom_color);
	g_debug("- win_data->use_custom_theme = %d", win_data->use_custom_theme);
	g_debug("- win_data->ansi_color_sub_menu = %p", win_data->ansi_color_sub_menu);
	g_debug("- win_data->ansi_color_menuitem = %p", win_data->ansi_color_menuitem);
	for (i=0; i<COLOR; i++)
	{
		print_color(i, "win_data->color", win_data->color[i]);
		print_color(i, "win_data->color_inactive", win_data->color_inactive[i]);
	}
	for (i=0; i<THEME*2; i++)
	{
		g_debug("- win_data->menuitem_theme[%d] = %p", i, win_data->menuitem_theme[i]);
		if (win_data->menuitem_theme[i])
			g_debug("- win_data->menuitem_theme[%d] (name)= %s", i, gtk_widget_get_name(win_data->menuitem_theme[i]));
	}
	for (i=0; i<ERASE_BINDING; i++)
		g_debug("- win_data->menuitem_erase_binding[%d] = %p", i, win_data->menuitem_erase_binding[i]);
	g_debug("- win_data->current_menuitem_erase_binding = %p", win_data->current_menuitem_erase_binding);
	for (i=0; i<CURSOR_SHAPE; i++)
		g_debug("- win_data->menuitem_cursor_shape[%d] = %p", i, win_data->menuitem_cursor_shape[i]);
	g_debug("- win_data->current_menuitem_cursor_shape = %p", win_data->current_menuitem_cursor_shape);
	g_debug("- win_data->color_brightness = %1.3f", win_data->color_brightness);
	g_debug("- win_data->color_brightness_inactive = %1.3f", win_data->color_brightness_inactive);
	g_debug("- win_data->page_width = %d", win_data->page_width);
	g_debug("- win_data->fill_tabs_bar = %d", win_data->fill_tabs_bar);
	g_debug("- win_data->tabs_bar_position = %d", win_data->tabs_bar_position);
	g_debug("- win_data->page_name = %s", win_data->page_name);
	g_debug("- win_data->reuse_page_names = %d", win_data->reuse_page_names);
	g_debug("- win_data->page_names = %s", win_data->page_names);
	print_array("win_data->splited_page_names", win_data->splited_page_names);
	g_debug("- win_data->page_names_no = %d", win_data->page_names_no);
	g_debug("- win_data->max_page_names_no = %d", win_data->max_page_names_no);
	g_debug("- win_data->page_shows_number = %d", win_data->page_shows_number);
	g_debug("- win_data->page_shows_encoding = %d", win_data->page_shows_encoding);
	g_debug("- win_data->page_shows_current_cmdline = %d", win_data->page_shows_current_cmdline);
	g_debug("- win_data->page_shows_window_title = %d", win_data->page_shows_window_title);
	g_debug("- win_data->page_shows_current_dir = %d", win_data->page_shows_current_dir);
	g_debug("- win_data->use_color_page = %d", win_data->use_color_page);
	g_debug("- win_data->check_root_privileges = %d", win_data->check_root_privileges);
	g_debug("- win_data->bold_current_page_name = %d", win_data->bold_current_page_name);
	g_debug("- win_data->bold_action_page_name = %d", win_data->bold_action_page_name);
	for (i=0; i<PAGE_COLOR; i++)
		g_debug("- win_data->user_page_color[%d] = %s", i, win_data->user_page_color[i]);
	g_debug("- win_data->font_anti_alias = %d", win_data->font_anti_alias);
	g_debug("- win_data->default_font_name = %s", win_data->default_font_name);
	g_debug("- win_data->restore_font_name = %s", win_data->restore_font_name);
	g_debug("- win_data->default_column = %ld", win_data->default_column);
	g_debug("- win_data->default_row = %ld", win_data->default_row);
	g_debug("- win_data->word_chars = %s", win_data->word_chars);
	g_debug("- win_data->show_scroll_bar = %d", win_data->show_scroll_bar);
	g_debug("- win_data->scroll_bar_position = %d", win_data->scroll_bar_position);
	g_debug("- win_data->scrollback_lines = %d", win_data->scrollback_lines);
	g_debug("- win_data->dim_text = %d", win_data->dim_text);
	g_debug("- win_data->cursor_blinks = %d", win_data->cursor_blinks);
	g_debug("- win_data->allow_bold_text = %d", win_data->allow_bold_text);
	g_debug("- win_data->open_url_with_ctrl_pressed = %d", win_data->open_url_with_ctrl_pressed);
	g_debug("- win_data->disable_url_when_ctrl_pressed = %d", win_data->disable_url_when_ctrl_pressed);
	g_debug("- win_data->audible_bell = %d", win_data->audible_bell);
	g_debug("- win_data->urgent_bell = %d", win_data->urgent_bell);
	g_debug("- win_data->urgent_bell_status = %d", win_data->urgent_bell_status);
	g_debug("- win_data->urgent_bell_focus_in_event_id = %ld", win_data->urgent_bell_focus_in_event_id);
	g_debug("- win_data->erase_binding = %d", win_data->erase_binding);
	g_debug("- win_data->cursor_shape = %d", win_data->cursor_shape);
	g_debug("- win_data->prime_user_datas_inited = %d", win_data->prime_user_datas_inited);
	g_debug("- win_data->prime_user_settings_inited = %d", win_data->prime_user_settings_inited);
	g_debug("- win_data->confirm_to_close_multi_tabs = %d", win_data->confirm_to_close_multi_tabs);
	g_debug("- win_data->confirm_to_execute_command = %d", win_data->confirm_to_execute_command);
	g_debug("- win_data->executable_command_whitelist = %s", win_data->executable_command_whitelist);
	print_array("win_data->executable_command_whitelists", win_data->executable_command_whitelists);
	g_debug("- win_data->execute_command_in_new_tab = %d", win_data->execute_command_in_new_tab);
	g_debug("- win_data->join_as_new_tab = %d", win_data->join_as_new_tab);
	g_debug("- win_data->running_process_whitelist = %s", win_data->running_process_whitelist);
	print_array("win_data->running_process_whitelists", win_data->running_process_whitelists);
	g_debug("- win_data->confirm_to_paste = %d", win_data->confirm_to_paste);
	g_debug("- win_data->pastable_text_editor_whitelist = %s", win_data->pastable_text_editor_whitelist);
	print_array("win_data->pastable_text_editor_whitelists", win_data->pastable_text_editor_whitelists);

	g_debug("- win_data->find_string = %s", win_data->find_string);
	g_debug("- win_data->find_case_sensitive = %d", win_data->find_case_sensitive);
	g_debug("- win_data->find_use_perl_regular_expressions = %d", win_data->find_use_perl_regular_expressions);

	g_debug("- win_data->checking_menu_item = %d", win_data->checking_menu_item);
	g_debug("- win_data->kill_color_demo_vte = %d", win_data->kill_color_demo_vte);
	g_debug("- win_data->confirmed_profile_is_invalid = %d", win_data->confirmed_profile_is_invalid);
	g_debug("- win_data->temp_data = %s", win_data->temp_data);

// ---- page_data ---- //
	g_debug("- page_data->window = %p", page_data->window);
	g_debug("- page_data->notebook = %p", page_data->notebook);
	g_debug("- page_data->page_no = %d", page_data->page_no);
	g_debug("- page_data->label = %p", page_data->label);
	g_debug("- page_data->label_text = %p", page_data->label_text);
	g_debug("- page_data->label_button = %p", page_data->label_button);
	g_debug("- page_data->hbox = %p", page_data->hbox);
	g_debug("- page_data->tab_box = %p", page_data->tab_box);
	g_debug("- page_data->vte = %p", page_data->vte);
	g_debug("- page_data->scroll_bar = %p", page_data->scroll_bar);
	g_debug("- page_data->encoding_str = %s", page_data->encoding_str);
	g_debug("- page_data->locale = %s", page_data->locale);
	g_debug("- page_data->VTE_CJK_WIDTH_STR = %s", page_data->VTE_CJK_WIDTH_STR);
	g_debug("- page_data->page_name = %s", page_data->page_name);
	gchar *cmdline = get_cmdline(page_data->pid);
	g_debug("- page_data->pid = %d, cmdline = %s", page_data->pid, cmdline);
	g_free(cmdline);
#ifdef SAFEMODE
	if (page_data->vte)
#endif
		g_debug("- page_data row x col = (%ld x %ld)", vte_terminal_get_row_count(VTE_TERMINAL(page_data->vte)),
							       vte_terminal_get_column_count(VTE_TERMINAL(page_data->vte)));
	cmdline = get_cmdline(page_data->current_tpgid);
	g_debug("- page_data->current_tpgid = %d, cmdline = %s", page_data->current_tpgid, cmdline);
	g_free(cmdline);
	cmdline = get_cmdline(page_data->displayed_tpgid);
	g_debug("- page_data->displayed_tpgid = %d, cmdline = %s", page_data->displayed_tpgid, cmdline);
	g_free(cmdline);
	g_debug("- page_data->pid_cmdline = %s", page_data->pid_cmdline);
	g_debug("- page_data->custom_page_name = %s", page_data->custom_page_name);
	g_debug("- page_data->tab_color = %s (%p)", page_data->tab_color, page_data->tab_color);
	g_debug("- page_data->pwd = %s", page_data->pwd);
	g_debug("- page_data->is_root = %d", page_data->is_root);
	g_debug("- page_data->is_bold = %d", page_data->is_bold);
	g_debug("- page_data->should_be_bold = %d", page_data->should_be_bold);
	g_debug("- page_data->window_title_updated = %d", page_data->window_title_updated);
	g_debug("- page_data->page_update_method = %d", page_data->page_update_method);
	g_debug("- page_data->window_title_signal = %ld", page_data->window_title_signal);
	g_debug("- page_data->timeout_id = %d", page_data->timeout_id);
	g_debug("- page_data->urgent_bell_handler_id = %ld", page_data->urgent_bell_handler_id);
	g_debug("- page_data->child_exited_handler_id = %ld", page_data->child_exited_handler_id);
	g_debug("- page_data->font_name = %s", page_data->font_name);
	g_debug("- page_data->font_size = %d", page_data->font_size);
	g_debug("- page_data->check_root_privileges = %d", page_data->check_root_privileges);
	g_debug("- page_data->page_shows_window_title = %d", page_data->page_shows_window_title);
	g_debug("- page_data->page_shows_current_dir = %d", page_data->page_shows_current_dir);
	g_debug("- page_data->page_shows_current_cmdline = %d", page_data->page_shows_current_cmdline);
	g_debug("- page_data->bold_action_page_name = %d", page_data->bold_action_page_name);
#ifdef SAFEMODE
	if ((page_data) && (page_data->window_title_tpgid))
	{
#endif
		cmdline = get_cmdline(*(page_data->window_title_tpgid));
		g_debug("- page_data->*window_title_tpgid = %d (%s)", *(page_data->window_title_tpgid), cmdline);
		g_free(cmdline);
#ifdef SAFEMODE
	}
	if (page_data->lost_focus)
#endif
		g_debug("- page_data->*lost_focus = %d", *(page_data->lost_focus));
#ifdef SAFEMODE
	if (page_data->current_vte)
#endif
		g_debug("- page_data->*current_vte = %p", *(page_data->current_vte));
	g_debug("- page_data->window_title_pwd = %s", page_data->window_title_pwd);
	g_debug("- page_data->custom_window_title = %d", page_data->custom_window_title);
	for (i=0; i<COMMAND; i++)
		g_debug("- page_data->tag[%d] = %d", i, page_data->tag[i]);
	g_debug("- page_data->match_regex_setted = %d", page_data->match_regex_setted);
}

void print_array(gchar *name, gchar **data)
{
	if (data)
	{
		gint i = 0;
		while (data[i])
		{
			g_debug("- %s %d = %s", name, i, data[i]);
			i++;
		}
	}
	else
		g_debug("- %s = (NULL)", name);
}

void print_color(gint no, gchar *name, GdkRGBA color)
{
	if (no<0)
		g_debug("- %s = %0.4f, %0.4f, %0.4f, %0.4f",
			name,
			color.alpha,
			color.red,
			color.green,
			color.blue);
	else
		g_debug("- %s (%2d) = %0.4f, %0.4f, %0.4f, %0.4f",
			name,
			no,
			color.alpha,
			color.red,
			color.green,
			color.blue);
}
#endif

void win_data_dup(struct Window *win_data_orig, struct Window *win_data)
{
#ifdef DETAIL
	g_debug("! Launch win_data_dup() with win_data_orig = %p, win_data = %p", win_data_orig, win_data);
#endif
#ifdef SAFEMODE
	if ((win_data_orig==NULL) || (win_data==NULL)) return;
#endif
	gint i;

	// The win_data->window is created already before win_data_dup() is launched.
	GtkWidget *window_orig = win_data->window;

	// The following datas may come from new_window() and already do g_strdup();
	// We should save it before do memcpy()

	gchar *init_dir = win_data->init_dir;
	gchar *home = win_data->home;
	gchar *shell = win_data->shell;
	gchar *wmclass_name = win_data->wmclass_name;
	gchar *wmclass_class = win_data->wmclass_class;
	gchar *runtime_locale_list = win_data->runtime_locale_list;
	gchar *runtime_encoding = win_data->runtime_encoding;
	gchar *runtime_LC_MESSAGES = win_data->runtime_LC_MESSAGES;
	gchar *environment = win_data->environment;

	memcpy( win_data, win_data_orig, sizeof(* win_data_orig));

// ---- environ and command line option ---- //

	if (init_dir)
		win_data->init_dir = init_dir;
	else
		win_data->init_dir = g_strdup(win_data->init_dir);

	if (home)
		win_data->home = home;
	else
		win_data->home = g_strdup(win_data_orig->home);

	if (shell)
		win_data->shell = shell;
	else
		win_data->shell = g_strdup(win_data_orig->shell);

	if (wmclass_name)
		win_data->wmclass_name = wmclass_name;
	else
		win_data->wmclass_name = g_strdup(win_data_orig->wmclass_name);

	if (wmclass_class)
		win_data->wmclass_class = wmclass_class;
	else
		win_data->wmclass_class = g_strdup(win_data_orig->wmclass_class);

	if (runtime_locale_list)
		win_data->runtime_locale_list = runtime_locale_list;
	else
		win_data->runtime_locale_list= g_strdup(win_data_orig->runtime_locale_list);

	if (runtime_encoding)
		win_data->runtime_encoding = runtime_encoding;
	else
		win_data->runtime_encoding = g_strdup(win_data_orig->runtime_encoding);

	if (runtime_LC_MESSAGES)
		win_data->runtime_LC_MESSAGES = runtime_LC_MESSAGES;
	else
		win_data->runtime_LC_MESSAGES = g_strdup(win_data_orig->runtime_LC_MESSAGES);

	if (environment)
		win_data->environment = environment;
	else
		win_data->environment = g_strdup(win_data_orig->environment);

	win_data->geometry = g_strdup(win_data_orig->geometry);
#ifdef SAFEMODE
	if (win_data_orig->warned_locale_list)
#endif
		win_data->warned_locale_list = g_string_new(win_data_orig->warned_locale_list->str);
	for (i=0; i<3; i++) win_data->encoding_locale_menuitems[i] = NULL;
	win_data->default_encoding = g_strdup(win_data_orig->default_encoding);
	win_data->encoding_sub_menu = NULL;
	// win_data->default_menuitem_encoding;

	win_data->default_locale = g_strdup(win_data_orig->default_locale);
	win_data->locales_list = g_strdup(win_data_orig->locales_list);
	win_data->locale_sub_menu = NULL;

	win_data->default_shell = g_strdup(win_data_orig->default_shell);
	// win_data->VTE_CJK_WIDTH;
	win_data->VTE_CJK_WIDTH_STR = g_strdup(win_data_orig->VTE_CJK_WIDTH_STR);
	// win_data->argc;
	// win_data->argv;
	// win_data->command;
	win_data->init_tab_number = 1;
	// win_data->login_shell;
	// win_data->utmp;
	win_data->subitem_new_window_from_list = NULL;
	win_data->menuitem_new_window_from_list = NULL;
	win_data->subitem_load_profile_from_list = NULL;
	win_data->menuitem_load_profile_from_list = NULL;

	// win_data->use_custom_profile;
	win_data->profile = g_strdup(win_data_orig->profile);
	win_data->specified_profile = NULL;
	win_data->profile_dir_modtime = -1;
	win_data->menuitem_auto_save = NULL;
	// win_data->auto_save;

// ---- the component of a single window ---- //

	// win_data->startup_fullscreen;
	// win_data->fullscreen;
	// win_data->true_fullscreen;
	// win_data->fullscreen_show_tabs_bar;
	// win_data->fullscreen_show_scroll_bar;
	// win_data->window_status;

	win_data->window = window_orig;
	win_data->notebook = NULL;
	// win_data->show_close_button_on_tab;
	// win_data->show_close_button_on_all_tab;
	win_data->current_vte = NULL;
	// win_data->window_title_shows_current_page;
	if (win_data->custom_window_title_str)
	{
		win_data->custom_window_title_str = g_strdup(win_data_orig->custom_window_title_str);
		update_window_title(win_data->window, win_data->custom_window_title_str,
				    win_data->window_title_append_package_name);
	}

	win_data->custom_tab_names_str = NULL;
	win_data->custom_tab_names_strs = NULL;

	win_data->window_title_tpgid=0;
	if (win_data_orig->use_rgba == -1) win_data->use_rgba = 1;
	// win_data->use_rgba_orig;
	// win_data->transparent_window;
	// win_data->window_opacity;
	// win_data->enable_key_binding;
	for (i=0; i<KEYS; i++)
		win_data->user_keys[i].value = g_strdup(win_data_orig->user_keys[i].value);
	win_data->hints_type = HINTS_FONT_BASE;
#  ifdef GEOMETRY
	fprintf(stderr, "\033[1;%dm!! win_data_dup(win_data %p): set win_data->hints_type = %d !!\033[0m\n",
		ANSI_COLOR_BLUE, win_data, win_data->hints_type);
#  endif
	// win_data->resize_type;
	// win_data->geometry_width;
	// win_data->geometry_height;
	// win_data->lost_focus;
	// win_data->keep_vte_size;

// ---- the component of a single menu ---- //

	win_data->menu = NULL;
	// win_data->menu_activated;
	win_data->menuitem_trans_win = NULL;
	win_data->menuitem_trans_bg = NULL;
	// win_data->show_color_selection_menu;
	// win_data->show_resize_menu;
	// win_data->font_resize_ratio;
	// win_data->window_resize_ratio;
	// win_data->show_background_menu;
	// win_data->show_change_page_name_menu;
	// win_data->show_exit_menu;
	// win_data->enable_hyperlink;
	for (i=0; i<REGEX; i++)
		win_data->user_regex[i] = g_strdup(win_data_orig->user_regex[i]);
	for (i=0; i<COMMAND; i++)
	{
		win_data->user_command[i].command = g_strdup(win_data_orig->user_command[i].command);
		win_data->user_command[i].environ = g_strdup(win_data_orig->user_command[i].environ);
		win_data->user_command[i].environments = split_string(win_data->user_command[i].environ, " ", -1);
		win_data->user_command[i].locale = g_strdup(win_data_orig->user_command[i].locale);
		win_data->user_command[i].match_regex = g_strdup(win_data_orig->user_command[i].match_regex);
		win_data->user_command[i].match_regex_orig = g_strdup(win_data_orig->user_command[i].match_regex_orig);
	}
	win_data->menuitem_copy_url = NULL;
	win_data->menuitem_dim_text = NULL;
	win_data->menuitem_dim_window = NULL;
	win_data->menuitem_cursor_blinks = NULL;
	win_data->menuitem_allow_bold_text = NULL;
	win_data->menuitem_open_url_with_ctrl_pressed = NULL;
	win_data->menuitem_disable_url_when_ctrl_pressed = NULL;
	win_data->menuitem_audible_bell = NULL;
	win_data->menuitem_copy_on_select = NULL;
	win_data->menuitem_urgent_bell = NULL;
	win_data->menuitem_show_tabs_bar = NULL;
	win_data->menuitem_hide_tabs_bar = NULL;
	win_data->menuitem_hide_scroll_bar = NULL;
	// win_data->show_copy_paste_menu;
	win_data->menuitem_copy = NULL;
	win_data->menuitem_paste = NULL;
	win_data->menuitem_clipboard = NULL;
	win_data->menuitem_primary = NULL;

// ---- the color used in vte ---- //

	// win_data->fg_color;
	// win_data->fg_color_inactive;
	// win_data->custom_cursor_color;
	// win_data->cursor_color;
	// win_data->bg_color;
	// win_data->menuitem_invert_color
	win_data->menuitem_invert_color = NULL;

	// win_data->color_theme_str_orig will always be NULL
	for (i=0; i<COLOR; i++)
	{
		win_data->color[i] = win_data_orig->color[i];
		win_data->color_inactive[i] = win_data_orig->color_inactive[i];
	}
	for (i=0; i<THEME*2; i++)
		win_data->menuitem_theme[i] = NULL;
	win_data->current_menuitem_theme = NULL;
	// win_data->have_custom_color;
	// win_data->use_custom_theme;
	for (i=0; i<ANSI_THEME_MENUITEM; i++) win_data->ansi_theme_menuitem[i] = NULL;
	win_data->ansi_color_sub_menu = NULL;
	win_data->ansi_color_menuitem = NULL;
	// win_data->color_brightness;
	// win_data->color_brightness_inactive;

// ---- tabs on notebook ---- //

	// win_data->page_width;
	// win_data->fill_tabs_bar;
	// win_data->tabs_bar_position;

	win_data->page_name = g_strdup(win_data_orig->page_name);
	// win_data->reuse_page_names;
	win_data->page_names = g_strdup(win_data_orig->page_names);
	win_data->splited_page_names = split_string(win_data->page_names, " ", -1);
	// win_data->page_names_no;
	// win_data->max_page_names_no;

	// win_data->page_shows_number;
	// win_data->page_shows_encoding;
	// win_data->page_shows_current_cmdline;
	// win_data->page_shows_window_title;
	// win_data->page_shows_current_dir;
	// win_data->use_color_page;
	// win_data->check_root_privileges;
	// win_data->bold_current_page_name;
	// win_data->bold_action_page_name;

	for (i=0; i<PAGE_COLOR; i++)
		win_data->user_page_color[i] = g_strdup(win_data_orig->user_page_color[i]);

// ---- font ---- //
	// win_data->font_anti_alias;
	win_data->default_font_name = g_strdup(win_data_orig->default_font_name);
	win_data->restore_font_name = g_strdup(win_data_orig->restore_font_name);

// ---- other settings for init a vte ---- //

	// win_data->default_column;
	// win_data->default_row;
	win_data->word_chars = g_strdup(win_data_orig->word_chars);
	// win_data->show_scroll_bar;
	// win_data->scroll_bar_position;
	// win_data->scrollback_lines;
	// win_data->dim_text;
	// win_data->dim_window;
	// win_data->cursor_blinks;
	// win_data->allow_bold_text;
	// win_data->open_url_with_ctrl_pressed;
	// win_data->disable_url_when_ctrl_pressed;
	// win_data->audible_bell;
	// win_data->urgent_bell;
	// win_data->urgent_bell_status;
	win_data->urgent_bell_focus_in_event_id = 0;
	// win_data->erase_binding;
	for (i=0; i<ERASE_BINDING; i++)
		win_data->menuitem_erase_binding[i] = NULL;
	win_data->current_menuitem_erase_binding = NULL;
	// win_data->cursor_shape;
	for (i=0; i<CURSOR_SHAPE; i++)
		win_data->menuitem_cursor_shape[i] = NULL;
	win_data->current_menuitem_cursor_shape = NULL;
// ---- other ---- //

	// win_data->confirm_to_close_multi_tabs;
	// win_data->prime_user_datas_inited;
	// win_data->prime_user_settings_inited;
	// win_data->confirm_to_execute_command;
	win_data->executable_command_whitelist = g_strdup(win_data_orig->executable_command_whitelist);
	win_data->executable_command_whitelists = split_string(win_data->executable_command_whitelist, "\t", -1);

	// win_data->execute_command_in_new_tab;
	// win_data->join_as_new_tab;
	win_data->running_process_whitelist = g_strdup(win_data_orig->running_process_whitelist);
	win_data->running_process_whitelists = split_string(win_data->running_process_whitelist, "\t", -1);
	win_data->pastable_text_editor_whitelist = g_strdup(win_data_orig->pastable_text_editor_whitelist);
	win_data->pastable_text_editor_whitelists = split_string(win_data->pastable_text_editor_whitelist, "\t", -1);

	win_data->find_string = g_strdup(win_data_orig->find_string);
	// win_data->find_case_sensitive;
	// win_data->find_use_perl_regular_expressions;
	// the new window makes its own (search.c)
	win_data->overlay = NULL;
	win_data->search_bar = NULL;
	win_data->search_entry = NULL;
	win_data->search_status = NULL;
	win_data->search_case_button = NULL;
	win_data->search_regex_button = NULL;
	win_data->link_target = NULL;

	// win_data->checking_menu_item;
	// win_data->dialog_activated;
	// win_data->kill_color_demo_vte;
	// win_data->adding_page;
	// win_data->confirmed_profile_is_invalid;
	win_data->temp_data = NULL;
}

void update_window_hint(struct Window *win_data,
			struct Page *page_data)
{
#ifdef DETAIL
	g_debug("! Launch update_window_hint() with win_data = %p, page_data = %p",
		win_data, page_data);
#endif
#ifdef SAFEMODE
	if ((win_data==NULL) || (page_data==NULL) || (page_data->notebook==NULL)) return;
#endif
	if (gtk_notebook_get_n_pages(GTK_NOTEBOOK(page_data->notebook)) == 1 &&
	    page_data->font_size == 0)
		win_data->hints_type = HINTS_FONT_BASE;
	else if ((check_if_every_vte_is_using_restore_font_name(win_data)) ||
		  win_data->window_status)
		win_data->hints_type = HINTS_FONT_BASE;
	else
		win_data->hints_type = HINTS_NONE;
#  ifdef GEOMETRY
	fprintf(stderr, "\033[1;%dm!! update_window_hint(win_data %p): set win_data->hints_type = %d (page_data->font_size = %d)!!\033[0m\n",
		ANSI_COLOR_BLUE, win_data, win_data->hints_type, page_data->font_size);
#  endif

#ifdef GEOMETRY
	fprintf(stderr, "@ \033[1;%dmupdate_window_hint\033[0m(\033[1;%dm%p\033[0m): "
			"Call \033[1;%dmwindow_resizable\033[0m(\033[1;%dm%d\033[0m)!\n",
			ANSI_COLOR_YELLOW, ANSI_COLOR_RED+(GPOINTER_TO_INT(win_data->window)%6),
			win_data->window, ANSI_COLOR_MAGENTA, ANSI_COLOR_CYAN, win_data->hints_type);
#endif
	window_resizable(page_data->window, page_data->vte, win_data->hints_type);
}

gboolean hide_and_show_tabs_bar(struct Window *win_data , Switch_Type show_tabs_bar)
{
#ifdef DETAIL
	g_debug("! Launch hide_and_show_tabs_bar() with win_data = %p, show_tabs_bar = %d",
		win_data, show_tabs_bar);
#endif
#ifdef SAFEMODE
	if ((win_data==NULL) || (win_data->notebook==NULL)) return FALSE;
#endif
	gboolean show = get_hide_or_show_tabs_bar(win_data, show_tabs_bar);
	if (show == gtk_notebook_get_show_tabs(GTK_NOTEBOOK(win_data->notebook))) return FALSE;

	if (win_data->window_status == WINDOW_NORMAL)
	{
#  ifdef GEOMETRY
		fprintf(stderr, "\033[1;%dm!! hide_and_show_tabs_bar(win_data %p)(GEOMETRY_AUTOMATIC): "
				"Calling keep_gtk3_window_size() with hints_type = %d\n",
			ANSI_COLOR_MAGENTA, win_data, win_data->hints_type);
#  endif
		win_data->resize_type = GEOMETRY_AUTOMATIC;
		keep_gtk3_window_size(win_data, FALSE);
	}
	if (win_data->window_status == WINDOW_RESIZING_TO_NORMAL)
	{
#  ifdef GEOMETRY
		fprintf(stderr, "\033[1;%dm!! hide_and_show_tabs_bar(win_data %p)(GEOMETRY_CUSTOM): "
				"Calling keep_gtk3_window_size() with hints_type = %d\n",
			ANSI_COLOR_MAGENTA, win_data, win_data->hints_type);
#  endif
		win_data->resize_type = GEOMETRY_CUSTOM;
		keep_gtk3_window_size(win_data, FALSE);
	}

	gtk_notebook_set_show_tabs(GTK_NOTEBOOK(win_data->notebook), show);
	if (show)
		set_widget_thickness(win_data->notebook, 1);
	else
		set_widget_thickness(win_data->notebook, 0);
#ifdef GEOMETRY
		fprintf(stderr, "\033[1;34m!! hide_and_show_tabs_bar(win_data %p): call gtk_notebook_set_show_border() with show = %d\033[0m\n",
			win_data, show);
#endif
	gtk_notebook_set_show_border(GTK_NOTEBOOK(win_data->notebook), show);

	if (show)
		set_widget_can_not_get_focus(win_data->notebook);

	return TRUE;
}

gboolean get_hide_or_show_tabs_bar(struct Window *win_data, Switch_Type show_tabs_bar)
{
#ifdef DETAIL
	g_debug("! Launch get_hide_or_show_tabs_bar() with win_data = %p, show_tabs_bar = %d",
		win_data, show_tabs_bar);
#endif
#ifdef SAFEMODE
	if ((win_data==NULL) || (win_data->notebook==NULL)) return FALSE;
#endif

	gboolean show = gtk_notebook_get_show_tabs(GTK_NOTEBOOK(win_data->notebook));
	switch (show_tabs_bar)
	{
		case AUTOMATIC:
			if ((gtk_notebook_get_n_pages(GTK_NOTEBOOK(win_data->notebook)) > 1) &&
			     ((win_data->window_status==WINDOW_NORMAL) ||
			      (win_data->window_status==WINDOW_RESIZING_TO_NORMAL) ||
			      (win_data->window_status==WINDOW_APPLY_PROFILE_NORMAL) ||
			      (win_data->window_status==WINDOW_MAX_WINDOW)))
				show = TRUE;
			else
				show = FALSE;
			break;
		case TEMPORARY_ON:
			win_data->show_tabs_bar = AUTOMATIC;
			// fall through
		case ON:
		case FORCE_ON:
			show = TRUE;
			break;
		case TEMPORARY_OFF:
			win_data->show_tabs_bar = AUTOMATIC;
			// fall through
		case OFF:
		case FORCE_OFF:
			show = FALSE;
			break;
		default:
#  ifdef FATAL
			print_switch_out_of_range_error_dialog("hide_and_show_tabs_bar",
							       "show_tabs_bar",
							       show_tabs_bar);
#  endif
			break;
	}

	return show;
}

void set_widget_can_not_get_focus(GtkWidget *widget)
{
#ifdef DETAIL
	g_debug("! Launch set_widget_can_not_get_focus() with widget = %p", widget);
#endif
#ifdef SAFEMODE
	if (widget==NULL) return;
#endif
	gtk_widget_set_can_focus(GTK_WIDGET (widget), FALSE);
}

gboolean hide_scrollback_lines(GtkWidget *menu_item, struct Window *win_data)
{
#ifdef DETAIL
	g_debug("! Launch hide_scrollback_lines()");
#endif
#ifdef SAFEMODE
	if (win_data==NULL) return FALSE;
#endif
	gboolean show = TRUE;
#ifdef SAFEMODE
	if (win_data->menuitem_hide_scroll_bar)
#endif
		show = gtk_check_menu_item_get_active (GTK_CHECK_MENU_ITEM(win_data->menuitem_hide_scroll_bar));

	win_data->show_scroll_bar = AUTOMATIC;
	switch (win_data->window_status)
	{
		case WINDOW_NORMAL:
		case WINDOW_RESIZING_TO_NORMAL:
		case WINDOW_MAX_WINDOW:
		case WINDOW_APPLY_PROFILE_NORMAL:
			if (show==FALSE) win_data->show_scroll_bar = FORCE_OFF;
			break;
		case WINDOW_MAX_WINDOW_TO_FULL_SCREEN:
		case WINDOW_FULL_SCREEN:
		case WINDOW_START_WITH_FULL_SCREEN:
		case WINDOW_APPLY_PROFILE_FULL_SCREEN:
			if (show) win_data->show_scroll_bar = FORCE_ON;
			break;
		default:
#ifdef FATAL
			print_switch_out_of_range_error_dialog("hide_scrollback_lines", "win_data->window_status", win_data->window_status);
#endif
			break;

	}

	gint i;
	struct Page *page_data = NULL;

	GPtrArray *all_pages = get_pages_in_window(win_data);
	for (i=0; i<all_pages->len; i++)
	{
		page_data = g_ptr_array_index(all_pages, i);
#ifdef SAFEMODE
		if (page_data==NULL) continue;
#endif
		show_and_hide_scroll_bar(page_data, show);
	}
	g_ptr_array_unref(all_pages);

	// Trying to keep vte size
	if (win_data->window_status == WINDOW_NORMAL)
	{
#  ifdef GEOMETRY
		fprintf(stderr, "\033[1;%dm!! hide_scrollback_lines(win_data %p)(GEOMETRY_AUTOMATIC): "
				"Calling keep_gtk3_window_size() with hints_type = %d\033[0m\n",
			ANSI_COLOR_MAGENTA, win_data, win_data->hints_type);
#  endif
		win_data->resize_type = GEOMETRY_AUTOMATIC;
		keep_gtk3_window_size(win_data, FALSE);
	}
	if (win_data->window_status == WINDOW_RESIZING_TO_NORMAL)
	{
#  ifdef GEOMETRY
		fprintf(stderr, "\033[1;%dm!! hide_scrollback_lines(win_data %p)(GEOMETRY_CUSTOM): "
				"Calling keep_gtk3_window_size() with hints_type = %d\033[0m\n",
			ANSI_COLOR_MAGENTA, win_data, win_data->hints_type);
#  endif
		win_data->resize_type = GEOMETRY_CUSTOM;
		keep_gtk3_window_size(win_data, FALSE);
	}
	return TRUE;
}

gboolean fullscreen_show_hide_scroll_bar(struct Window *win_data)
{
#ifdef DETAIL
	g_debug("! Launch fullscreen_show_hide_scroll_bar() with win_data = %p", win_data);
#endif
#ifdef SAFEMODE
	if ((win_data==NULL) || (win_data->menuitem_hide_scroll_bar==NULL)) return FALSE;
#endif
	gboolean show = check_show_or_hide_scroll_bar(win_data);
	gboolean current_show = gtk_check_menu_item_get_active (GTK_CHECK_MENU_ITEM(win_data->menuitem_hide_scroll_bar));
	if (show == current_show) return FALSE;

	gtk_check_menu_item_set_active (GTK_CHECK_MENU_ITEM(win_data->menuitem_hide_scroll_bar),
					show);
	hide_scrollback_lines(win_data->menuitem_hide_scroll_bar, win_data);
	return TRUE;
}

gboolean confirm_to_paste_form_clipboard(Clipboard_Type type, struct Window *win_data, struct Page *page_data)
{
#ifdef DETAIL
	g_debug("! Launch confirm_to_paste_form_clipboard() with type = %d, win_data = %p, page_data = %p",
		type, win_data, page_data);
#endif
#ifdef SAFEMODE
	if (page_data==NULL) return FALSE;
#endif
	gchar **stats = get_pid_stat(get_tpgid(page_data->pid), 4);
	gboolean pasted = FALSE;
	if ((stats) &&
	    (check_string_in_array(stats[2], win_data->pastable_text_editor_whitelists) == FALSE))
		pasted = show_clipboard_dialog(type, win_data, page_data, CONFIRM_TO_PASTE_TEXTS_TO_VTE_TERMINAL);

	g_strfreev(stats);
	return pasted;
}

gboolean show_clipboard_dialog(Clipboard_Type type, struct Window *win_data,
			       struct Page *page_data, Dialog_Type_Flags dialog_type)
{
#ifdef DETAIL
	g_debug("! Launch show_clipboard_dialog() with type = %d, win_data = %p, page_data = %p, dialog_type = %d",
		type, win_data, page_data, dialog_type);
#endif
#ifdef SAFEMODE
	if (win_data==NULL) return FALSE;
#endif
	gboolean pasted = FALSE;
	GtkClipboard *clipboard = NULL;
	switch (type)
	{
		case SELECTION_CLIPBOARD:
		{
			extern GtkClipboard *selection_clipboard;
			clipboard = selection_clipboard;
			break;
		}
		case SELECTION_PRIMARY:
		{
			extern GtkClipboard *selection_primary;
			clipboard = selection_primary;
			break;
		}
		default:
#ifdef FATAL
			print_switch_out_of_range_error_dialog("show_clipboard_dialog", "type", type);
#endif
			break;
	}
#ifdef SAFEMODE
	if (clipboard==NULL) return FALSE;
#endif
	gchar *clipboard_str = gtk_clipboard_wait_for_text(clipboard);
	gchar *old_temp_data = win_data->temp_data;
	switch (dialog_type)
	{
		case CONFIRM_TO_PASTE_TEXTS_TO_VTE_TERMINAL:
			win_data->temp_data = colorful_max_new_lines(clipboard_str, 0, 7);
			break;
		case GENERAL_INFO:
		{
			gchar *tmp_str = colorful_max_new_lines(clipboard_str, -1, 7);
			if (tmp_str)
				win_data->temp_data = g_strdup_printf("%s%c%s%c%s",
								      _("Clipboard"), SEPARATE_CHAR, "Clipboard", SEPARATE_CHAR, tmp_str);
			else
				win_data->temp_data = NULL;
			g_free(tmp_str);
			break;
		}
		default:
#ifdef FATAL
			print_switch_out_of_range_error_dialog("show_clipboard_dialog", "dialog_type", dialog_type);
#endif
			break;
	}
	if (win_data->temp_data)
	{
		GtkResponseType response = dialog(NULL, dialog_type);
		if ((response==GTK_RESPONSE_OK) || (response==GTK_RESPONSE_YES) || (response==GTK_RESPONSE_ACCEPT))
		{
			if (dialog_type == CONFIRM_TO_PASTE_TEXTS_TO_VTE_TERMINAL)
			{
#ifdef SAFEMODE
				if (page_data!=NULL)
				{
#endif
					if (response==GTK_RESPONSE_ACCEPT)
					{
						gchar **old_clipboard_strs = split_string(clipboard_str, "\n\r", -1);
						gchar *new_clipboard_str = convert_array_to_string(old_clipboard_strs, '\0');
						if (new_clipboard_str) gtk_clipboard_set_text(clipboard, new_clipboard_str, -1);
						g_free(new_clipboard_str);
						g_strfreev(old_clipboard_strs);
					}
					else if (response==GTK_RESPONSE_YES)
					{
						gchar *join_clipboard_str = join_pasted_lines(clipboard_str);
						if (join_clipboard_str) gtk_clipboard_set_text(clipboard, join_clipboard_str, -1);
						g_free(join_clipboard_str);
					}
					switch (type)
					{
						case SELECTION_CLIPBOARD:
							vte_terminal_paste_clipboard(VTE_TERMINAL(page_data->vte));
							break;
						case SELECTION_PRIMARY:
							vte_terminal_paste_primary(VTE_TERMINAL(page_data->vte));
							break;
						default:
#ifdef FATAL
							print_switch_out_of_range_error_dialog("show_clipboard_dialog", "type", type);
#endif
							break;
					}

					// recover the text in clipboard
					if ((response==GTK_RESPONSE_ACCEPT) || (response==GTK_RESPONSE_YES))
					{
						if (clipboard_str) gtk_clipboard_set_text(clipboard, clipboard_str, -1);
					}
#ifdef SAFEMODE
				}
#endif
			}
		}
		pasted = TRUE;
	}
	g_free(clipboard_str);
	g_free(win_data->temp_data);
	win_data->temp_data = old_temp_data;

	return pasted;
}
