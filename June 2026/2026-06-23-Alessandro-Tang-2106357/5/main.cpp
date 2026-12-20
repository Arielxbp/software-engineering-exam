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
#include <chrono>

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
        m.quantity = rng_.uniformInt(a3_ + b3_ * pid_, a4_ + b4_ * pid_);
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
                reply.quantity = m.quantity;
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
    ServerProcess(int pid, int C, int F, int P, int Q, int W, double tau0, double tau1, MessageBus &bus, RandomGenerator &rng, std::vector<std::pair<int, int>> &inventory, double a5_, double b5_, double &rr)
        : pid_(pid), C_(C), F_(F), P_(P), Q_(Q), W_(W), tau0_(tau0), tau1_(tau1), bus_(bus), rng_(rng), inventory_(inventory), a5_(a5_), b5_(b5_), rr_(rr), sellBuy_(0.0), updateDbTime_(0.0) {
        x_.assign(C_ + 1, 0.0);
        y_.assign(C_ + 1, 0);
        z_.assign(C_ + 1, 0.0);
    }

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

            std::vector<double> weights(P_, 0.0);
            for (int i = 1; i <= P_; ++i) {
                double z = z_[i];
                if (z > 0.0) {
                    int gi = inventory_[i].first;
                    weights[i - 1] = (gi > 0) ? (1.0 / (gi * z)) : (1.0 / z);
                }
            }

            int item_and_supplier;
            double sumW = 0.0;
            for (double w : weights) sumW += w;
            if (sumW > 0.0) {
                item_and_supplier = rng_.discrete(weights) + 1;
            } else {
                item_and_supplier = rng_.uniformInt(1, P_);
            }

            Message m;
            m.time = currentTime;
            m.sender = pid_;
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
                    int cid = m.sender;
                    if (cid >= 1 && cid <= C_) {
                        double t = currentTime;
                        double prev_z = z_[cid];
                        int prev_y = y_[cid];
                        double prev_x = x_[cid];
                        z_[cid] = prev_z * prev_y / (prev_y + 1.0) + (t - prev_x) / (prev_y + 1.0);
                        y_[cid] = prev_y + 1;
                        x_[cid] = t;
                    }

                    int requested = (int)m.quantity;
                    int canSend = std::min(inventory_[m.item].first, requested);
                    inventory_[m.item].first -= canSend;
                    sellBuy_ += canSend * inventory_[m.item].second;
                }
            }
            nextReadTime_ = currentTime + 0.1;
        }
        rr_ = sellBuy_ / currentTime;
    }

private:
    int pid_, C_, F_, P_, Q_, W_;
    double tau0_, tau1_;
    MessageBus &bus_;
    RandomGenerator &rng_;
    double nextReadTime_;
    std::vector<std::pair<int, int>> &inventory_;
    double a5_, b5_;
    double &rr_;
    double sellBuy_;
    double updateDbTime_;

    std::vector<double> x_;
    std::vector<int> y_;
    std::vector<double> z_;
};

double runMsims(double H, int M, int P, int Q, int W, double a1, double a2, double a3, double a4, double a5, double b1, double b2, double b3, double b4, double b5, double tau0, double tau1, double r, RandomGenerator &rng) {
    Statistics stats;
    int C = P;
    int F = P;


    for (int m = 0; m < M; ++m) {
        MessageBus bus(601);
        DiscreteEventSystem system;

        std::vector<std::pair<int, int>> inventory;
        inventory.assign(P + 1, {0, 0});
        for (int i = 1; i <= P; ++i) {
            inventory[i].first = rng.uniformInt(0, W);
            inventory[i].second = rng.uniformInt(b5, b5 * 2);
        }
        double rr = 0.0;

        for (int i = 0; i < C; ++i) {
            system.emplaceProcess<CustomerProcess>(i + 1, P, Q, a1, a2, a3, a4, b1, b2, b3, b4, bus, rng);
        }
        for (int i = 0; i < F; ++i) {
            system.emplaceProcess<SupplierProcess>(C + i + 2, P, Q, bus, rng);
        }
        system.emplaceProcess<ServerProcess>(600, C, F, P, Q, W, tau0, tau1, bus, rng, inventory, a5, b5, rr);
        system.emplaceProcess<NetworkRouter>(bus, rng, 0.1, r);

        DiscreteEventSimulator sim(system);
        sim.run(H);

        stats.addSample(rr);
    }
    return stats.mean();
}

}

int main() {
    auto start = std::chrono::high_resolution_clock::now();
    SELib::RandomGenerator rng(std::random_device{}());
    SELib::ParameterParser parser;
    if (!parser.parseFile("parameters.txt")) return 1;

    double H = parser.getDouble("H");
    int M = parser.getInt("M");

    int P = parser.getInt("P");
    int Q = parser.getInt("Q");
    int W = parser.getInt("W");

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

    double max_rr = -1e18;
    std::vector<int> best_x;
    std::vector<int> best_y;

    for (int x = 0; x <= 100; ++x) {
        for (int y = 0; y <= 100; ++y) {
            printf("Testing x=%d, y=%d\n", x, y);
            double tau0 = (a1 + b1) * W * (x / 100.0);
            double tau1 = (a2 + b2 * P) * W * (y / 100.0);
            if (tau0 <= 0.0) tau0 = 0.1;
            if (tau1 <= 0.0) tau1 = 0.1;
            double rr = SELib::runMsims(H, M, P, Q, W, a1, a2, a3, a4, a5, b1, b2, b3, b4, b5, tau0, tau1, r, rng);
            if (rr > max_rr) {
                max_rr = rr;
                best_x.clear();
                best_y.clear();
                best_x.push_back(x);
                best_y.push_back(y);
            } else if (rr == max_rr) {
                best_x.push_back(x);
                best_y.push_back(y);
            }
        }
    }

    int idx = 0;
    if (best_x.size() > 1) {
        idx = rng.uniformInt(0, best_x.size() - 1);
    }
    int opt_x = best_x[idx];
    int opt_y = best_y[idx];
    double opt_tau0 = (a1 + b1) * W * (opt_x / 100.0);
    double opt_tau1 = (a2 + b2 * P) * W * (opt_y / 100.0);

    std::ofstream outFile("results.txt");
    outFile << "2026-06-23-Alessandro-Tang-2106357" << std::endl;
    outFile << "RR " << std::fixed << std::setprecision(6) << max_rr << std::endl;
    outFile << "x " << opt_x << std::endl;
    outFile << "y " << opt_y << std::endl;
    outFile << "tau0 " << std::fixed << std::setprecision(6) << opt_tau0 << std::endl;
    outFile << "tau1 " << std::fixed << std::setprecision(6) << opt_tau1 << std::endl;
    // Print elapsed time
    auto end = std::chrono::high_resolution_clock::now();
    std::chrono::duration<double> elapsed = end - start;
    printf("Elapsed time: %.2f seconds\n", elapsed.count());
    return 0;
}
