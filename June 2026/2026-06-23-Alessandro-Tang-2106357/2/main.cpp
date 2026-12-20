#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <iomanip>
#include "include/IO.hpp"
#include "include/Random.hpp"
#include "include/Geometry.hpp"

namespace SELib {

struct UAV {
    Point3D pos;
    Point3D target;
};

struct SimResult {
    double collisionRate;
    double avgFinalDistance;
};

SimResult run_one_simulation(double T, double H, double L, double V, double D, int N, double a, double b, double r, double A, double B, RandomGenerator &rng) {

    // Init UAVs and targets
    std::vector<UAV> uavs(N);
    for (int i = 0; i < N; ++i) {
        uavs[i].pos = {rng.uniform(-L, L), rng.uniform(-L, L), rng.uniform(-L, L)};
        uavs[i].target = {rng.uniform(-L, L), rng.uniform(-L, L), rng.uniform(-L, L)};
    }

    // Init angles
    std::vector<double> thetas(N);
    std::vector<double> phis(N);
    for (int i = 0; i < N; ++i) {
        thetas[i] = rng.uniform(0, M_PI);
        phis[i] = rng.uniform(0, 2 * M_PI);
    }

    long long totalCollisions = 0;

    // Check collisions at t = 0
    for (int i = 0; i < N; ++i) {
        for (int j = i + 1; j < N; ++j) {
            if (uavs[i].pos.distanceTo(uavs[j].pos) < D) {
                totalCollisions++;
            }
        }
    }

    // Number of steps
    int numSteps = (int)std::floor(H / T + 1e-9);

    // Simulate movement
    for (int t = 0; t < numSteps; ++t) {

        std::vector<int> chosenU(N);
        std::vector<int> chosenW(N);

        // Choose control for each UAV (minimize J(i, t+2) = A*d_i(t+2) - B*F(t+2,i))
        for (int i = 0; i < N; ++i) {

            // Find neighbors (drones within distance r at current time)
            std::vector<int> neighbors;
            for (int j = 0; j < N; ++j) {
                if (j != i && uavs[i].pos.distanceTo(uavs[j].pos) <= r) {
                    neighbors.push_back(j);
                }
            }

            double bestJ = INFINITY;
            std::vector<int> bestU, bestW;

            // Current velocity v_i(t)
            double vx0 = V * std::sin(thetas[i]) * std::cos(phis[i]);
            double vy0 = V * std::sin(thetas[i]) * std::sin(phis[i]);
            double vz0 = V * std::cos(thetas[i]);

            // Position at t+1 (does not depend on u, w)
            double x_t1 = uavs[i].pos.x + T * vx0;
            double y_t1 = uavs[i].pos.y + T * vy0;
            double z_t1 = uavs[i].pos.z + T * vz0;

            // Try all 9 combinations of u, w in {-1, 0, 1}
            for (int u = -1; u <= 1; ++u) {
                for (int w = -1; w <= 1; ++w) {

                    double theta_t1 = thetas[i] + T * a * u;
                    double phi_t1 = phis[i] + T * b * w;

                    // Velocity at t+1
                    double vx1 = V * std::sin(theta_t1) * std::cos(phi_t1);
                    double vy1 = V * std::sin(theta_t1) * std::sin(phi_t1);
                    double vz1 = V * std::cos(theta_t1);

                    // Predicted position at t+2
                    double px = x_t1 + T * vx1;
                    double py = y_t1 + T * vy1;
                    double pz = z_t1 + T * vz1;

                    Point3D predicted(px, py, pz);

                    // d_i(t+2): distance to target
                    double di = predicted.distanceTo(uavs[i].target);

                    // J(i, t+2) = A*d_i(t+2) - B*F(t+2, i)
                    double J;
                    if (neighbors.empty()) {
                        J = A * di;
                    } else {
                        double F = INFINITY;
                        for (int j : neighbors) {
                            double dist = predicted.distanceTo(uavs[j].pos);
                            if (dist < F) {
                                F = dist;
                            }
                        }
                        J = A * di - B * F;
                    }

                    if (J < bestJ - 1e-12) {
                        printf("UAV %d, u=%d, w=%d, J=%.6f is new best\n", i, u, w, J);
                        bestJ = J;
                        bestU.clear();
                        bestW.clear();
                        bestU.push_back(u);
                        bestW.push_back(w);
                    } else if (std::abs(J - bestJ) < 1e-12) {
                        bestU.push_back(u);
                        bestW.push_back(w);
                    }
                }
            }

            // Random tie-break among best candidates
            int idx = rng.uniformInt(0, (int)bestU.size() - 1);
            chosenU[i] = bestU[idx];
            chosenW[i] = bestW[idx];
        }

        // Move all UAVs using current velocities v_i(t)
        for (int i = 0; i < N; ++i) {
            double vx = V * std::sin(thetas[i]) * std::cos(phis[i]);
            double vy = V * std::sin(thetas[i]) * std::sin(phis[i]);
            double vz = V * std::cos(thetas[i]);

            uavs[i].pos.x += T * vx;
            uavs[i].pos.y += T * vy;
            uavs[i].pos.z += T * vz;
        }

        // Update angles
        for (int i = 0; i < N; ++i) {
            thetas[i] += T * a * chosenU[i];
            phis[i] += T * b * chosenW[i];
        }

        // Check collisions at time t+1
        for (int i = 0; i < N; ++i) {
            for (int j = i + 1; j < N; ++j) {
                if (uavs[i].pos.distanceTo(uavs[j].pos) < D) {
                    totalCollisions++;
                }
            }
        }
    }

    // Compute average final distance from targets D(H)
    double sumDist = 0.0;
    for (int i = 0; i < N; ++i) {
        sumDist += uavs[i].pos.distanceTo(uavs[i].target);
    }
    double avgDist = sumDist / N;

    return {totalCollisions / H, avgDist};
}

}

int main() {

    // Generate random seed
    SELib::RandomGenerator rng(std::random_device{}());

    // Init parser
    SELib::ParameterParser parser;
    if (!parser.parseFile("parameters.txt")) {
        return 1;
    }

    // Extract parameters
    double T = parser.getDouble("T");
    double H = parser.getDouble("H");
    double L = parser.getDouble("L");
    double V = parser.getDouble("V");
    int N = parser.getInt("N");
    int M = parser.getInt("M");
    double a = parser.getDouble("a");
    double b = parser.getDouble("b");
    double r = parser.getDouble("r");
    double A = parser.getDouble("A");
    double B = parser.getDouble("B");
    double D = parser.getDouble("D");

    // Accumulators
    double totalCollisionRate = 0.0;
    double totalAvgDistance = 0.0;

    // Run M simulations
    for (int i = 0; i < M; ++i) {
        SELib::SimResult res = SELib::run_one_simulation(T, H, L, V, D, N, a, b, r, A, B, rng);
        totalCollisionRate += res.collisionRate;
        totalAvgDistance += res.avgFinalDistance;
    }

    double avgCollisionRate = totalCollisionRate / M;
    double avgDistance = totalAvgDistance / M;

    // Output result
    std::ofstream outFile("results.txt");
    outFile << "2026-06-23-Alessandro-Tang-2106357" << std::endl;
    outFile << "C " << avgCollisionRate << std::endl;
    outFile << "D " << avgDistance << std::endl;
    return 0;
}
