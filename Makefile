EE_BIN = BOOT.ELF
EE_OBJS = src/main.o src/audsrv_irx.o

EE_INCS = -I$(PS2SDK)/ee/include -I$(PS2SDK)/common/include -I$(GSKIT)/include
EE_LDFLAGS = -L$(PS2SDK)/ee/lib -L$(GSKIT)/lib
EE_LIBS = -lgskit -ldmakit -lpad -laudsrv -lpatches -lc -lkernel

all: $(EE_BIN)

src/audsrv_irx.c:
	bin2c $(PS2SDK)/iop/irx/audsrv.irx src/audsrv_irx.c audsrv_irx

clean:
	rm -f $(EE_BIN) $(EE_OBJS) src/audsrv_irx.c

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
