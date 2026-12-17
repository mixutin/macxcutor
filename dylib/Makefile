CXX       := clang++
CXXFLAGS  := -std=c++17 -O2 -fPIC -Wall -Wno-unused-function -Wno-unused-variable -arch arm64
LDFLAGS   := -dynamiclib -arch arm64 -framework Foundation
SRCS      := bootstrap.cpp scheduler_hook.cpp scanner.cpp ipc.cpp script.cpp identity.cpp notify.cpp
OBJS      := $(SRCS:.cpp=.o)
OUT       := ../build/macxcutor.dylib

all: $(OUT)

$(OUT): $(OBJS)
	@mkdir -p ../build
	$(CXX) $(LDFLAGS) -install_name @executable_path/macxcutor.dylib -o $@ $(OBJS)
	codesign --force --sign - --entitlements ../scripts/dylib.entitlements \
		--options= $@
	@echo "built $@"

%.o: %.cpp macxcutor.hpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS) $(OUT)
