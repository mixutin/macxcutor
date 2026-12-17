CC       := clang
CFLAGS   := -O2 -Wall -arch arm64
OUT      := ../build/macxcutor-inject

all: $(OUT)

$(OUT): macxcutor-inject.c
	@mkdir -p ../build
	$(CC) $(CFLAGS) -o $@ $<
	codesign --force --sign - --entitlements inject.entitlements \
	    --options= $@
	@echo "built $@"

clean:
	rm -f $(OUT)
