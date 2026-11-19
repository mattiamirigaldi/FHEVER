#############################
# ----- CONFIGURATION ----- #
#############################

RM 				:= rm -f
MAKE 			:= make

# Project root directory
ROOT 			:= $(realpath ../../..)
MEM_DIR			:= $(realpath .)
MEM_GEN_DIR     := /software/dk/tsmc65/memory/sram/generated
BUILD_DIR		:= $(ROOT)/build/memories

# Memory compiler executable
SRAM_COMPILER	:= mc2
LIB2DB_SCRIPT	:= mem_lib2db.tcl

# MC2 memory compiler
MC2_DIR			:= /software/dk/tsmc65/memory/sram/Compiler
MC2_COMPILER 	:= tsn65lpllspsramwor_20060901_220a
MC2_PL_SCRIPT 	:= tsn65lpllspsramwor_220a
MC2_CONFIG_FILE	:= config.conf

# Generated SRAM Macros directories
SRAM_OUT_DIR 		:= $(filter %, $(wildcard ts*_220a))
LIB_DIR 			:= SYNOPSYS
DB_DIR 				:= DB

# SRAM .lib files
SRAM_NLDM_FILES		:= $(patsubst %, %/$(LIB_DIR), $(SRAM_OUT_DIR))
SRAM_NLDM_FILES		:= $(foreach name, $(SRAM_NLDM_FILES), $(wildcard $(name)/*.lib))
SRAM_NLDM_FILES_LC  := $(addprefix $(MEM_GEN_DIR)/, $(SRAM_NLDM_FILES))

#######################
# ----- TARGETS ----- #
#######################

# SRAM target (default)
.PHONY: sram
sram:
	$(MAKE) sram-all && \
	$(MAKE) sram-db

# SRAM targets

sram-db: | .check-lc
	cd $(BUILD_DIR) && \
	export MEMORIES_LIB_FILES="$(SRAM_NLDM_FILES_LC)" && \
	export MEMORIES_DB_DIR="$(MEM_GEN_DIR)/$(DB_DIR)" && \
	lc_shell -batch -f ../../hw/asic/memories/$(LIB2DB_SCRIPT)
	$(RM) -r $(BUILD_DIR)/*.log $(BUILD_DIR)/*.txt

sram-all: .check-config
	@echo "Moving to $(MEM_GEN_DIR) ..." && \
	cd $(MEM_GEN_DIR) && \
	$(MC2_DIR)/$(MC2_COMPILER)/$(MC2_PL_SCRIPT).pl -file $(MEM_DIR)/$(MC2_CONFIG_FILE) && \
	$(RM) -f ./*.cfg 

# Utilities
# ---------
# Output directories
%/:
	@mkdir -p $@

# Clean build
.PHONY: clean
clean:
	$(RM) -r $(SRAM_OUT_DIR)
	$(RM) -r $(BUILD_DIR)

.PHONY: .check-lc
.check-lc:
	@if [ `which lc_shell &> /dev/null` ]; then \
	printf -- "### ERROR: 'lc_shell' is not in PATH.\n" >&2; \
	exit 1; fi

.PHONY: .check-config
.check-config:
	@if [ ! -f config.conf ]; then \
		printf -- "### ERROR: 'config.conf' is missing in the current directory.\n" >&2; \
		exit 1; \
	fi

.PHONY: .test
.test:
	@echo SRAM_DB_DIR $(MEM_DIR)/$(DB_DIR)
	@echo SRAM_OUT_DIR $(SRAM_OUT_DIR)
	@echo MEM_DIR $(MEM_DIR)
	@echo MEM_GEN_DIR $(MEM_GEN_DIR)
	@echo MC2_CONFIG_FILE $(MC2_CONFIG_FILE)
	@echo SRAM_NLDM_FILES $(SRAM_NLDM_FILES)
