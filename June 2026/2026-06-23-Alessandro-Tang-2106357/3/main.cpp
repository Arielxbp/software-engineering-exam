#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <algorithm>
#include <iomanip>
#include "include/DES.hpp"
#include "include/IO.hpp"
#include "include/Random.hpp"
#include "include/Stat.hpp"

namespace SELib {

class CustomerProcess : public DiscreteEventProcess {
public:
    CustomerProcess(int pid, int P, int Q, double a1, double a2, double a3, double a4, double b1, double b2, double b3, double b4, MessageBus &bus, RandomGenerator &rng)
        : pid_(pid), P_(P), Q_(Q), a1_(a1), a2_(a2), a3_(a3), a4_(a4), b1_(b1), b2_(b2), b3_(b3), b4_(b4), bus_(bus), rng_(rng) {}
    
    void initialize(double startTime) override {
        nextTime_ = startTime + rng_.uniform(a1_ + b1_ * pid_, a2_ + b2_ * pid_);
    }

    double nextEventTime() const override {
        return nextTime_;
    }

    void handleEvent(double currentTime) override {
        Message m;
        m.time = currentTime;
        m.sender = pid_;
        m.receiver = 600; // Server pid
        m.item = pid_;
        int rawQty = rng_.uniformInt(a3_ + b3_ * pid_, a4_ + b4_ * pid_);
        m.quantity = std::max(1, std::min(rawQty, Q_));
        bus_.procToNet(pid_).push(m);
        nextTime_ = currentTime + rng_.uniform(a1_ + b1_ * pid_, a2_ + b2_ * pid_);
    }

private:
    int pid_, P_, Q_;
    double nextTime_;
    double a1_, a2_, a3_, a4_, b1_, b2_, b3_, b4_;
    MessageBus &bus_;
    RandomGenerator &rng_;
};

class SupplierProcess : public DiscreteEventProcess {
public:
    SupplierProcess(int pid, int P, int Q, MessageBus &bus, RandomGenerator &rng)
        : pid_(pid), P_(P), Q_(Q), bus_(bus), rng_(rng) {}

    void initialize(double startTime) override {
        nextTime_ = startTime + 0.1;
    }
    
    double nextEventTime() const override {
        return nextTime_;
    }

    void handleEvent(double currentTime) override {
        
        if (currentTime >= nextTime_) {
            auto &inbox = bus_.netToProc(pid_);
            while (!inbox.empty()) {
                Message m = inbox.front(); inbox.pop();
                Message reply;
                reply.time = currentTime;
                reply.sender = pid_;
                reply.receiver = m.sender;
                reply.item = m.item;
                reply.quantity =  m.quantity;
                bus_.procToNet(pid_).push(reply);
            }
            nextTime_ = currentTime + 0.1;
        }
    }
private:
    int pid_, P_, Q_;
    double nextTime_;
    MessageBus &bus_;
    RandomGenerator &rng_;
};

class ServerProcess : public DiscreteEventProcess {
public:
    ServerProcess(int pid, int C, int F, int P, int Q, int W, double tau0, double tau1, MessageBus &bus, RandomGenerator &rng, std::vector<std::pair<int, double>> &inventory, double a5_, double b5_, double serverReadDelay = 0.0, double serverWriteDelay = 0.0)
        : pid_(pid), C_(C), F_(F), P_(P), Q_(Q), W_(W), tau0_(tau0), tau1_(tau1), bus_(bus), rng_(rng), inventory_(inventory), a5_(a5_), b5_(b5_), serverReadDelay_(serverReadDelay), serverWriteDelay_(serverWriteDelay), sellBuy_(0.0), updateDbTime_(0.0) {
    }

    double getSellBuy() const { return sellBuy_; }
    
    void initialize(double startTime) override {
        nextReadTime_ = startTime + 0.1;
    }

    double nextEventTime() const override {
        double t = nextReadTime_;
        t = std::min(t, updateDbTime_);
        return t;
    }
    
    void handleEvent(double currentTime) override {

        if (currentTime >= updateDbTime_) {

            Message m;
            m.time = currentTime;
            m.sender = pid_;
            int item_and_supplier = rng_.uniformInt(1, P_);
            m.receiver = C_ + item_and_supplier + 1;
            m.item = item_and_supplier;
            m.quantity = W_ - inventory_[item_and_supplier].first;
            bus_.procToNet(pid_).push(m);
            updateDbTime_ = currentTime + rng_.uniform(tau0_, tau1_);
        }

        if (currentTime >= nextReadTime_) {
            auto &inbox = bus_.netToProc(pid_);
            while (!inbox.empty()) {
                Message m = inbox.front(); inbox.pop();
                bool isSupply = (m.sender >= C_ + 2 && m.sender < C_ + 2 + F_);
                if (isSupply) {
                    inventory_[m.item].first += (int)m.quantity;
                    sellBuy_ -= a5_ + b5_ * m.quantity;
                } else {
                    int requested = (int)m.quantity;
                    int canSend = std::min(inventory_[m.item].first, requested);
                    inventory_[m.item].first -= canSend;
                    sellBuy_ += canSend * inventory_[m.item].second;
                }
            }
            nextReadTime_ = currentTime + 0.1;
        }
    }

private:

    int pid_, C_, F_, P_, Q_, W_;
    double tau0_, tau1_;
    MessageBus &bus_;
    RandomGenerator &rng_;
    double nextReadTime_;
    std::vector<std::pair<int, double>> &inventory_; // quantity, cost
    double a5_ , b5_;
    double serverReadDelay_, serverWriteDelay_;
    double sellBuy_;
    double updateDbTime_;
    

};
}

int main() {
    SELib::RandomGenerator rng(std::random_device{}());
    SELib::ParameterParser parser;
    if (!parser.parseFile("parameters.txt")) return 1;
    
    double H = parser.getDouble("H"); // Simulation horizon
    int M = parser.getInt("M"); // Number of simulations

    int P = parser.getInt("P");
    int Q = parser.getInt("Q");
    int W = parser.getInt("W");

    int C = P;
    int S = 1;
    int F = P;

    double a1 = parser.getDouble("a1");
    double a2 = parser.getDouble("a2");
    double a3 = parser.getDouble("a3");
    double a4 = parser.getDouble("a4");
    double a5 = parser.getDouble("a5");

    double b1 = parser.getDouble("b1");
    double b2 = parser.getDouble("b2");
    double b3 = parser.getDouble("b3");
    double b4 = parser.getDouble("b4");
    double b5 = parser.getDouble("b5");

    double r = parser.getDouble("r");
    double tau0 = parser.getDouble("tau0");
    double tau1 = parser.getDouble("tau1");


    SELib::Statistics stats;
    for (int m = 0; m < M; ++m) {
        SELib::MessageBus bus(601);
        SELib::DiscreteEventSystem system;
    
        std::vector<std::pair<int, double>> inventory; // quantity, cost
        inventory.assign(P + 1, {0, 0.0}); // 1-based indexing for items
        for (int i = 1; i <= P; ++i) {
            inventory[i].first = rng.uniformInt(0, W);
            inventory[i].second = rng.uniform(b5, b5 * 2);
        }


        for(int i=0; i<C; ++i) {
            system.emplaceProcess<SELib::CustomerProcess>(i+1, P, Q, a1, a2, a3, a4, b1, b2, b3, b4, bus, rng);
        }
        for(int i=0; i<F; ++i) {
            system.emplaceProcess<SELib::SupplierProcess>(C+i+2, P, Q, bus, rng);
        }
        auto &server = system.emplaceProcess<SELib::ServerProcess>(600, C, F, P, Q, W, tau0, tau1, bus, rng, inventory, a5, b5, 0, 0); // (serverReadDelay, serverWriteDelay)
        system.emplaceProcess<SELib::NetworkRouter>(bus, rng, 0.1, r); // (scanPeriod, networkDelay)

        SELib::DiscreteEventSimulator sim(system);
        sim.run(H);

        double rr = server.getSellBuy() / H;
        stats.addSample(rr);
    }
    std::ofstream outFile("results.txt");
    outFile << "2026-06-23-Alessandro-Tang-2106357" << std::endl;
    outFile << "RR " << std::fixed << std::setprecision(6) << stats.mean() << std::endl;
    return 0;
}