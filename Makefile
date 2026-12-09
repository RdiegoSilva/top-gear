EE_BIN = turbo.elf
EE_OBJS = main.o audsrv_irx.o
EE_LIBS = -lgskit -ldmakit -lpad -laudsrv -lpatches -lm
EE_INCS += -I$(GSKIT)/include -I$(PS2SDK)/ports/include
EE_LDFLAGS += -L$(GSKIT)/lib -L$(PS2SDK)/ports/lib

all: $(EE_BIN)

clean:
	rm -f $(EE_BIN) $(EE_OBJS)

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
