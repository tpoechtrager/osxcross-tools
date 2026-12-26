# Adds the commit and the build date of a program (--version) to OBJS.
# Included by the Makefile of a tool after OBJS, OBJ, ALL_FLAGS and COMMON are
# set and after its default goal, but before the rule that links the program.

OBJS += $(OBJ)/build-info.o

# build-info.sh decides on every build whether the file changes.
$(OBJ)/build-info.cpp: export BUILD_INFO_OPTIONS = $(CXX)|$(CXX_ID)|$(ALL_FLAGS)
$(OBJ)/build-info.cpp: FORCE
	@sh $(COMMON)/build-info.sh $@

$(OBJ)/build-info.o: $(OBJ)/build-info.cpp $(OBJ)/.config $(COMMON_PCH_FILE)
	$(call show,CXX $(notdir $<))
	$(Q)$(CXX) $(ALL_FLAGS) -c -o $@ $<
