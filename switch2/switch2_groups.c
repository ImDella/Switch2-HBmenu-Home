/* SPDX-License-Identifier: GPL-2.0-only
 * Copyright (c) 2026 ImDella
 * Virtual Groups (Switch 2 Groups / virtual folders) for Switch2-HBmenu-Home.
 * Stored in sdmc:/config/nx-hbmenu/switch2_groups.cfg (libconfig format).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <libconfig.h>

#include "switch2_groups.h"

typedef struct {
    char name[S2_GROUP_NAME_MAX];
    char apps[S2_MAX_APPS_PER_GROUP][PATH_MAX];
    int app_count;
} S2Group;

typedef struct {
    char path[PATH_MAX + 8];
    menuEntry_s *entry; /* NULL when missing or invalid on SD */
    bool tried;
} S2ExtCacheSlot;

static S2Group s_groups[S2_MAX_GROUPS];
static int s_group_count = 0;

static S2ExtCacheSlot *s_ext_cache = NULL;
static int s_ext_count = 0;
static int s_ext_cap = 0;

static void getGroupsPath(char *out, size_t out_size) {
    snprintf(out, out_size, "%s/config/nx-hbmenu/switch2_groups.cfg", menuGetRootBasePath());
}

static bool hasNroExtension(const char *path) {
    if (!path || !path[0])
        return false;
    const char *slash = strrchr(path, '/');
    const char *dot = strrchr(path, '.');
    if (!dot || (slash && dot < slash))
        return false;
    return strcasecmp(dot, ".nro") == 0;
}

static void resetNegativeCacheForPath(const char *path) {
    if (!path || !path[0])
        return;
    for (int i = 0; i < s_ext_count; i++) {
        if (strcmp(s_ext_cache[i].path, path) == 0 && s_ext_cache[i].entry == NULL) {
            s_ext_cache[i].tried = false;
            return;
        }
    }
}

void switch2GroupsClearCache(void) {
    for (int i = 0; i < s_ext_count; i++) {
        if (s_ext_cache[i].entry) {
            menuDeleteEntry(s_ext_cache[i].entry, 0);
            s_ext_cache[i].entry = NULL;
        }
    }
    free(s_ext_cache);
    s_ext_cache = NULL;
    s_ext_count = 0;
    s_ext_cap = 0;
}

void switch2GroupsSyncStarred(const char *path, bool starred) {
    if (!path || !path[0])
        return;
    for (int i = 0; i < s_ext_count; i++) {
        if (strcmp(s_ext_cache[i].path, path) == 0) {
            if (s_ext_cache[i].entry)
                s_ext_cache[i].entry->starred = starred;
            return;
        }
    }
}

void switch2GroupsLoad(void) {
    switch2GroupsClearCache();
    s_group_count = 0;
    config_t cfg;
    config_init(&cfg);

    char path[PATH_MAX + 64];
    getGroupsPath(path, sizeof(path));
    if (config_read_file(&cfg, path) != CONFIG_TRUE) {
        config_destroy(&cfg);
        return;
    }

    config_setting_t *list = config_lookup(&cfg, "groups");
    if (list && config_setting_is_list(list)) {
        int n = config_setting_length(list);
        if (n > S2_MAX_GROUPS) n = S2_MAX_GROUPS;
        for (int i = 0; i < n; i++) {
            config_setting_t *grp = config_setting_get_elem(list, (unsigned int)i);
            if (!grp) continue;
            const char *name = NULL;
            if (!config_setting_lookup_string(grp, "name", &name) || !name || !name[0])
                continue;

            S2Group *dst = &s_groups[s_group_count];
            memset(dst, 0, sizeof(*dst));
            snprintf(dst->name, sizeof(dst->name), "%s", name);

            config_setting_t *apps = config_setting_lookup(grp, "apps");
            if (apps && (config_setting_is_array(apps) || config_setting_is_list(apps))) {
                int m = config_setting_length(apps);
                for (int j = 0; j < m && dst->app_count < S2_MAX_APPS_PER_GROUP; j++) {
                    const char *app_path = config_setting_get_string_elem(apps, j);
                    if (!app_path || !app_path[0])
                        continue;
                    bool dup = false;
                    for (int k = 0; k < dst->app_count; k++) {
                        if (strcmp(dst->apps[k], app_path) == 0) {
                            dup = true;
                            break;
                        }
                    }
                    if (!dup) {
                        snprintf(dst->apps[dst->app_count], PATH_MAX, "%s", app_path);
                        dst->app_count++;
                    }
                }
            }
            s_group_count++;
        }
    }

    config_destroy(&cfg);
}

void switch2GroupsSave(void) {
    config_t cfg;
    config_init(&cfg);
    config_setting_t *root = config_root_setting(&cfg);
    config_setting_t *list = config_setting_add(root, "groups", CONFIG_TYPE_LIST);

    if (list) {
        for (int i = 0; i < s_group_count; i++) {
            config_setting_t *grp = config_setting_add(list, NULL, CONFIG_TYPE_GROUP);
            if (!grp) continue;
            config_setting_t *nm = config_setting_add(grp, "name", CONFIG_TYPE_STRING);
            if (nm) config_setting_set_string(nm, s_groups[i].name);

            config_setting_t *apps = config_setting_add(grp, "apps", CONFIG_TYPE_ARRAY);
            if (apps) {
                for (int j = 0; j < s_groups[i].app_count; j++) {
                    config_setting_t *el = config_setting_add(apps, NULL, CONFIG_TYPE_STRING);
                    if (el) config_setting_set_string(el, s_groups[i].apps[j]);
                }
            }
        }
    }

    char path[PATH_MAX + 64];
    getGroupsPath(path, sizeof(path));
    config_write_file(&cfg, path);
    config_destroy(&cfg);
}

int switch2GroupsCount(void) {
    return s_group_count;
}

const char *switch2GroupName(int group_idx) {
    if (group_idx < 0 || group_idx >= s_group_count)
        return "";
    return s_groups[group_idx].name;
}

int switch2GroupCreate(const char *name) {
    if (!name || !name[0] || s_group_count >= S2_MAX_GROUPS)
        return -1;
    int idx = s_group_count++;
    memset(&s_groups[idx], 0, sizeof(S2Group));
    snprintf(s_groups[idx].name, sizeof(s_groups[idx].name), "%s", name);
    switch2GroupsSave();
    return idx;
}

void switch2GroupRename(int group_idx, const char *new_name) {
    if (group_idx < 0 || group_idx >= s_group_count || !new_name || !new_name[0])
        return;
    snprintf(s_groups[group_idx].name, sizeof(s_groups[group_idx].name), "%s", new_name);
    switch2GroupsSave();
}

void switch2GroupDelete(int group_idx) {
    if (group_idx < 0 || group_idx >= s_group_count)
        return;
    for (int i = group_idx; i < s_group_count - 1; i++) {
        s_groups[i] = s_groups[i + 1];
    }
    s_group_count--;
    switch2GroupsSave();
}

bool switch2GroupContains(int group_idx, const char *path) {
    if (group_idx < 0 || group_idx >= s_group_count || !path || !path[0])
        return false;
    const S2Group *g = &s_groups[group_idx];
    for (int i = 0; i < g->app_count; i++) {
        if (strcmp(g->apps[i], path) == 0)
            return true;
    }
    return false;
}

bool switch2GroupToggleApp(int group_idx, const char *path) {
    if (group_idx < 0 || group_idx >= s_group_count || !path || !path[0])
        return false;
    S2Group *g = &s_groups[group_idx];
    for (int i = 0; i < g->app_count; i++) {
        if (strcmp(g->apps[i], path) == 0) {
            for (int j = i; j < g->app_count - 1; j++)
                memcpy(g->apps[j], g->apps[j + 1], PATH_MAX);
            g->app_count--;
            switch2GroupsSave();
            return false; /* removed */
        }
    }
    if (g->app_count < S2_MAX_APPS_PER_GROUP) {
        resetNegativeCacheForPath(path);
        snprintf(g->apps[g->app_count], PATH_MAX, "%s", path);
        g->app_count++;
        switch2GroupsSave();
        return true; /* added */
    }
    return false;
}

bool switch2GroupsHasAppInAny(const char *path) {
    if (!path || !path[0])
        return false;
    for (int i = 0; i < s_group_count; i++) {
        if (switch2GroupContains(i, path))
            return true;
    }
    return false;
}

static menuEntry_s *findEntryInMenu(menu_s *menu, const char *path, int *out_idx) {
    if (out_idx)
        *out_idx = -1;
    if (!menu || !path || !path[0])
        return NULL;
    int idx = 0;
    for (menuEntry_s *me = menu->firstEntry; me; me = me->next, idx++) {
        if (me->type == ENTRY_TYPE_FILE && strcmp(me->path, path) == 0) {
            if (out_idx)
                *out_idx = idx;
            return me;
        }
    }
    return NULL;
}

static menuEntry_s *resolveExternalEntry(const char *path) {
    if (!path || !path[0])
        return NULL;

    S2ExtCacheSlot *slot = NULL;
    for (int i = 0; i < s_ext_count; i++) {
        if (strcmp(s_ext_cache[i].path, path) == 0) {
            if (s_ext_cache[i].tried)
                return s_ext_cache[i].entry;
            slot = &s_ext_cache[i];
            break;
        }
    }

    if (!slot) {
        if (s_ext_count >= s_ext_cap) {
            int new_cap = (s_ext_cap > 0) ? (s_ext_cap * 2) : 16;
            S2ExtCacheSlot *grown = (S2ExtCacheSlot *)realloc(s_ext_cache, (size_t)new_cap * sizeof(S2ExtCacheSlot));
            if (!grown)
                return NULL;
            s_ext_cache = grown;
            s_ext_cap = new_cap;
        }
        slot = &s_ext_cache[s_ext_count++];
        memset(slot, 0, sizeof(*slot));
        size_t plen = strlen(path);
        if (plen >= sizeof(slot->path))
            plen = sizeof(slot->path) - 1;
        memcpy(slot->path, path, plen);
        slot->path[plen] = '\0';
    }

    slot->tried = true;
    slot->entry = NULL;

    if (!hasNroExtension(path) || !fileExists(path))
        return NULL;

    menuEntry_s *me = menuCreateEntry(ENTRY_TYPE_FILE);
    if (!me)
        return NULL;

    size_t plen = strlen(path);
    if (plen >= sizeof(me->path))
        plen = sizeof(me->path) - 1;
    memcpy(me->path, path, plen);
    me->path[plen] = '\0';

    const char *slash = strrchr(me->path, '/');
    const char *fname = (slash && slash[1]) ? (slash + 1) : me->path;

    if (!menuEntryLoad(me, fname, false, true)) {
        menuDeleteEntry(me, 0);
        return NULL;
    }

    slot->entry = me;
    return me;
}

int switch2GroupCollectEntries(int group_idx, menu_s *menu, menuEntry_s **out_entries, int *out_menu_indices, int max_out) {
    if (group_idx < 0 || group_idx >= s_group_count || !out_entries || max_out <= 0)
        return 0;
    const S2Group *g = &s_groups[group_idx];
    int count = 0;

    for (int i = 0; i < g->app_count && count < max_out; i++) {
        int midx = -1;
        menuEntry_s *me = findEntryInMenu(menu, g->apps[i], &midx);
        if (!me)
            me = resolveExternalEntry(g->apps[i]);
        if (!me)
            continue;

        bool dup = false;
        for (int k = 0; k < count; k++) {
            if (out_entries[k] == me) {
                dup = true;
                break;
            }
        }
        if (dup)
            continue;

        out_entries[count] = me;
        if (out_menu_indices)
            out_menu_indices[count] = midx;
        count++;
    }
    return count;
}

int switch2GroupCountPresent(int group_idx, menu_s *menu) {
    menuEntry_s *entries[S2_MAX_APPS_PER_GROUP];
    return switch2GroupCollectEntries(group_idx, menu, entries, NULL, S2_MAX_APPS_PER_GROUP);
}

int switch2GroupCollectIcons(int group_idx, menu_s *menu, menuEntry_s **out_entries, int max_out) {
    return switch2GroupCollectEntries(group_idx, menu, out_entries, NULL, max_out);
}
