CXX = g++
CXXFLAGS = -std=c++17 -O2 -Wall
SRC = appimage_installer.cpp
OUT_DIR = bin
TARGET_NAME = appimage_installer

TARGET = $(OUT_DIR)/$(TARGET_NAME)

all: $(TARGET)

$(TARGET): $(SRC) | $(OUT_DIR)
	@echo "Compiling $(SRC) to $(TARGET)..."
	$(CXX) $(CXXFLAGS) $(SRC) -o $(TARGET)
	@echo "Build successful! Executable is at: $(TARGET)"

$(OUT_DIR):
	@echo "Creating output directory: $(OUT_DIR)"
	mkdir -p $(OUT_DIR)

install: $(TARGET)
	@echo "Installing $(TARGET_NAME)..."
	cp $(TARGET) ~/bin/$(TARGET_NAME)
	@echo "$(TARGET_NAME) installed successfully."

clean:
	@echo "Cleaning up..."
	rm -rf $(OUT_DIR)
	@echo "Cleaned."


.PHONY: all clean