/* symtab.c — open-addressed hash table with a scope stack.
 *
 * Student-editable module.
 *
 * Names are interned char* pointers, so identity == pointer equality and the
 * hash is over the pointer value.  Shadowing is represented by inserting a
 * second entry for the same name at a deeper `depth`; lookup returns the entry
 * with the greatest depth along the probe chain.  On scope exit the entries
 * declared at that depth are removed.
 */
#include "svc.h"
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* Sentinel distinct from both NULL (empty) and any real interned pointer. */
static char tombstone_obj;
#define TOMBSTONE ((const char *)&tombstone_obj)

extern unsigned long interned_hash(const char *name);

typedef struct {
    const char *name;
    int slot;
    int depth;
} ScopeEntry;

static ScopeEntry *scope_log = NULL;
static size_t log_count = 0;
static size_t log_cap = 0;

static int rehashing = 0;

/* Content hash (FNV-1a): deterministic and address-independent. */
static unsigned long hash_ptr(const char *p) {
    return interned_hash(p);
    /*
    unsigned long h = 1469598103934665603UL;
    for (; *p; p++) { h ^= (unsigned char)*p; h *= 1099511628211UL; }
    return h;
    */
}

void symtab_init(Symtab *st) {
    st->cap = 16;
    st->count = 0;
    st->depth = 0;
    st->slots = calloc(st->cap, sizeof(SymSlot));
    log_count = 0;
    rehashing = 0;
}

void symtab_free(Symtab *st) {
    free(st->slots);
    st->slots = NULL;

    if (scope_log) free(scope_log);
    scope_log = NULL;
    log_count = 0;
    log_cap = 0;
}

void scope_push(Symtab *st) {
    st->depth++;
}

static void rehash(Symtab *st, int newcap) {
    SymSlot *old = st->slots;
    int oldcap = st->cap;
    st->slots = calloc(newcap, sizeof(SymSlot));
    st->cap = newcap;
    st->count = 0;
    rehashing = 1;
    for (int i = 0; i < oldcap; i++) {
        if (old[i].name && old[i].name != TOMBSTONE) {
            symtab_insert(st, old[i].name, old[i].type, old[i].slot);
            /* preserve depth (symtab_insert stamps current depth) */
            unsigned long h = hash_ptr(old[i].name);
            for (int p = 0; ; p++) {
                //int j = (int)((h + p) % st->cap);
                int j = (int)((h + p) & (st->cap - 1));
                if (st->slots[j].name == old[i].name && st->slots[j].slot == old[i].slot) {
                    st->slots[j].depth = old[i].depth;
                    break;
                }
            }
        }
    }
    rehashing = 0;
    free(old);
}

static void record_symbol(const char* name, int slot, int depth) {
    if (log_count == log_cap) {
        size_t nc = log_cap ? log_cap * 2 : 32;
        ScopeEntry *tmp = realloc(scope_log, nc * sizeof *scope_log);
        if (!tmp) exit(EXIT_FAILURE);
        scope_log = tmp;
        log_cap = nc;
    }
    scope_log[log_count].name = name;
    scope_log[log_count].slot = slot;
    scope_log[log_count].depth = depth;
    log_count++;
}

int symtab_insert(Symtab *st, const char *name, Type ty, int slot) {
    if ((st->count + 1) * 2 >= st->cap)
        rehash(st, st->cap * 2);

    unsigned long h = hash_ptr(name);
    for (int p = 0; ; p++) {
        int j = (int)((h + p) % st->cap);
        const char *k = st->slots[j].name;
        if (k == NULL || k == TOMBSTONE) {
            st->slots[j].name  = name;
            st->slots[j].type  = ty;
            st->slots[j].slot  = slot;
            st->slots[j].depth = st->depth;
            st->count++;
            if (!rehashing) 
                record_symbol(name, slot, st->depth);
            return slot;
        }
    }
}

SymSlot *symtab_lookup(Symtab *st, const char *name) {
    unsigned long h = hash_ptr(name);
    unsigned int mask = (unsigned int)(st->cap - 1);
    unsigned int j = (unsigned int)h & mask;

    SymSlot *best = NULL;
    for (int p = 0; ; p++) {
        //int j = (int)((h + p) % st->cap);
        //int j = (int)((h + p) & (st->cap - 1));
        SymSlot *entry = &st->slots[j];

        if (!entry->name) break;
        if (entry->name == name) 
            if (!best || entry->depth > best->depth)
                best = entry;

        j = (j + 1) & mask;
        /*

        const char *k = st->slots[j].name;
        if (k == NULL)
            break;                       // end of probe chain 
        if (k == name) {
            if (!best || st->slots[j].depth > best->depth)
                best = &st->slots[j];
        }
        */
        /* TOMBSTONE: keep probing */
    }
    return best;
}

void scope_pop(Symtab *st) {
    while (log_count > 0 && scope_log[log_count - 1].depth == st->depth) {
        ScopeEntry *entry = &scope_log[log_count - 1];
        unsigned long h = hash_ptr(entry->name);
        for (int p = 0; p < st->cap; ++p) {
            int j = (int)((h + p) & (st->cap - 1));
            SymSlot *slot = &st->slots[j];
            if (slot->name == NULL) break;
            if (slot->name == entry->name && slot->slot == entry->slot && slot->depth == entry->depth) {
                slot->name = TOMBSTONE;
                st->count--;
                break;
            }
        }
        log_count--;
    }
    st->depth--;
}
