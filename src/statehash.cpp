#include "statehash.h"

#include "rap.h"
#include "player.h"
#include "objects.h"
#include "enemy.h"
#include "shots.h"
#include "eshot.h"
#include "bonus.h"
#include "anims.h"
#include "tile.h"

extern int wRandSeed;
extern SHOTS first_shots, last_shots;
extern ESHOT first_eshot, last_eshot;
extern BONUS first_bonus, last_bonus;
extern ANIMS first_anims, last_anims;

static uint32_t h;

static void mix(uint32_t v)
{
    for (int i = 0; i < 4; i++)
    {
        h ^= (v >> (8 * i)) & 255;
        h *= 16777619u;
    }
}

uint32_t
RAP_StateHash(
    void
)
{
    int i, n;

    h = 2166136261u;
    mix((uint32_t)wRandSeed);
    mix((uint32_t)gl_cnt);
    mix((uint32_t)startendwave);
    mix((uint32_t)tilepos);
    mix((uint32_t)tileyoff);
    mix(plr.score);
    mix((uint32_t)plr.sweapon);

    for (i = 0; i < num_players; i++)
    {
        const Player *p = &players[i];
        mix((uint32_t)p->alive);
        mix((uint32_t)p->x);
        mix((uint32_t)p->y);
        mix((uint32_t)p->energy);
        mix((uint32_t)p->draw);
        mix((uint32_t)p->damage_pending);
        mix((uint32_t)p->b2_flag);
        mix((uint32_t)p->b3_flag);
    }

    for (i = 0; i < S_LAST_OBJECT; i++)
        mix((uint32_t)OBJS_GetAmt(i));

    n = 0;
    for (SPRITE_SHIP *e = first_enemy.next; e && e != &last_enemy; e = e->next, n++)
    {
        mix((uint32_t)e->x);
        mix((uint32_t)e->y);
        mix((uint32_t)e->hits);
    }
    mix((uint32_t)n);

    n = 0;
    for (SHOTS *s = first_shots.next; s && s != &last_shots; s = s->next, n++)
    {
        mix((uint32_t)s->x);
        mix((uint32_t)s->y);
        mix((uint32_t)s->owner);
        mix((uint32_t)s->curframe);
    }
    mix((uint32_t)n);

    n = 0;
    for (ESHOT *s = first_eshot.next; s && s != &last_eshot; s = s->next, n++)
    {
        mix((uint32_t)s->x);
        mix((uint32_t)s->y);
        mix((uint32_t)s->curframe);
    }
    mix((uint32_t)n);

    n = 0;
    for (BONUS *b = first_bonus.next; b && b != &last_bonus; b = b->next, n++)
    {
        mix((uint32_t)b->x);
        mix((uint32_t)b->y);
        mix((uint32_t)b->type);
        mix((uint32_t)b->countdown);
    }
    mix((uint32_t)n);

    n = 0;
    for (ANIMS *a = first_anims.next; a && a != &last_anims; a = a->next)
        n++;
    mix((uint32_t)n);

    return h;
}
