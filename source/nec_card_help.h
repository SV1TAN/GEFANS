/* GEFANS NEC card help text database.
 *
 * The detailed NEC5 card help is compiled into the executable so Windows
 * single-exe/static packages do not need external help files.
 */
#ifndef NEC_CARD_HELP_H
#define NEC_CARD_HELP_H

const char *nec_card_help_lookup(const char *mnemonic,int nec5,int is_geom);

#endif
