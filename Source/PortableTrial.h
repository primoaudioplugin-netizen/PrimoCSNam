#pragma once
#include <JuceHeader.h>

class PortableTrial final : private juce::Thread {
public:
 PortableTrial();
 ~PortableTrial() override;
 void refresh();
 void runSynchronously();
 bool active() const;
 juce::String description() const;
private:
 void run() override;
 struct Store;
 std::unique_ptr<Store> store;
 enum class State { checking, active, expired, clockError, storageError };
 std::atomic<State> state{State::checking};
 std::atomic<int> days{0};
 std::atomic<double> nextCheck{0};
};
