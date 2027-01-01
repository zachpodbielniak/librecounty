# rules.mk - librecounty build rules
#
# Copyright 2027 Zach Podbielniak
# SPDX-License-Identifier: AGPL-3.0-or-later

$(OBJDIR)/%.o: src/%.c config.mk | $(LRG_LIB)
	@mkdir -p $(@D)
	@echo "  CC      $<"
	@$(CC) $(CFLAGS_ALL) -c -o $@ $<

$(OBJDIR)/tests/%.o: tests/%.c config.mk | $(LRG_LIB)
	@mkdir -p $(@D)
	@echo "  CC      $<"
	@$(CC) $(CFLAGS_ALL) -c -o $@ $<

$(BUILDDIR)/tests/%: $(OBJDIR)/tests/%.o $(GAME_LIB) $(LRG_LIB)
	@mkdir -p $(@D)
	@echo "  LINK    $@"
	@$(CC) $(LDFLAGS_ALL) -o $@ $(filter-out $(LRG_LIB),$^) $(LIBS_ALL)

$(OBJDIR)/tools/%.o: tools/%.c config.mk | $(LRG_LIB)
	@mkdir -p $(@D)
	@echo "  CC      $<"
	@$(CC) $(CFLAGS_ALL) -c -o $@ $<

$(BUILDDIR)/tools/%: $(OBJDIR)/tools/%.o $(LRG_LIB)
	@mkdir -p $(@D)
	@echo "  LINK    $@"
	@$(CC) $(LDFLAGS_ALL) -o $@ $(filter-out $(LRG_LIB),$^) $(LIBS_ALL)
