#include <ctime>
#include <cstdlib>
#include "algorithm.h"
#include <random>
#include <algorithm>
#include <iostream>
#include <limits>
#include <vector>
#include <cmath>
#include <iomanip>

using namespace std;

// ==================== SearchEconomicsAlgorithm 實作 ====================

SearchEconomicsAlgorithm::SearchEconomicsAlgorithm() {
    random_device rd;
    randomGenerator.seed(rd());
}

SearchEconomicsAlgorithm::SearchEconomicsAlgorithm(const SEParameters& params) 
    : parameters(params) {
    random_device rd;
    randomGenerator.seed(rd());
}

void SearchEconomicsAlgorithm::RunSE(int dimension, int numSearchers, int numRegions, 
                                     int maxIterations, double minVal, double maxVal, int funcNum) {
    // 1. 設定參數
    parameters.dimension = dimension;
    parameters.numSearchers = numSearchers;
    parameters.numRegions = numRegions;
    parameters.maxIterations = maxIterations;
    parameters.minValue = minVal;
    parameters.maxValue = maxVal;
    parameters.isBinaryProblem = true;
    parameters.goodsPerRegion = 2; // 強制設定為 2，符合您的需求
    functionNumber = funcNum;
    
    cout << "Starting Improved SE Algorithm (UCB + Targeted Crossover)..." << endl;
    cout << "Dimension: " << dimension << ", Searchers: " << numSearchers 
         << ", Regions: " << numRegions << ", Max Iterations: " << maxIterations 
         << ", Goods/Region: " << parameters.goodsPerRegion << endl;
    
    // 2. 初始化容器
    regions.clear();
    searchers.clear();
    statistics = SEStatistics();
    fitnessHistory.clear();
    
    // 3. Resource Arrangement (RA) - 初始化與分配
    resourceArrangement();
    
    // 4. 主要迭代循環
    for (int iteration = 0; iteration < maxIterations; iteration++) {
        
        // 核心步驟：D-T-E-R 都在這裡完成
        visionSearch();
        
        // 輔助步驟：更新全域統計與歷史
        // (Marketing Research 的功能已整合進 Vision Search 的即時更新中，這裡僅做資料整理)
        marketingResearch(); 
        
        updateGlobalStatistics();
        fitnessHistory.push_back(statistics.globalBest.fitness);
        
        // 每10回合輸出
        if (iteration % 10 == 0) {
            printProgress(iteration);
        }
        
        // 終止條件
        if (shouldTerminate()) {
            cout << "Early termination at iteration " << (iteration + 1) << endl;
            for (int remaining = iteration + 1; remaining < maxIterations; remaining++) {
                fitnessHistory.push_back(statistics.globalBest.fitness);
            }
            break;
        }
    }
    
    printFinalResults();
}

// ==================== Resource Arrangement ====================

void SearchEconomicsAlgorithm::resourceArrangement() {
    cout << "Resource Arrangement phase..." << endl;
    
    // 初始化區域 (ta, tb 設為 1 避免 log(0) 或除以 0)
    regions.resize(parameters.numRegions);
    for (int j = 0; j < parameters.numRegions; j++) {
        regions[j] = Region(j, parameters.goodsPerRegion);
        regions[j].ta = 1; 
        regions[j].tb = 1; 
        
        // 產生初始商品
        for (int k = 0; k < parameters.goodsPerRegion; k++) {
            Solution good = generateRandomSolutionForRegion(parameters.dimension, j);
            evaluateSolution(good);
            regions[j].addGood(good);
        }
        regions[j].updateRegionBest();
    }
    
    // 初始化搜尋者
    searchers.resize(parameters.numSearchers);
    for (int i = 0; i < parameters.numSearchers; i++) {
        searchers[i] = Searcher(i, parameters.dimension, parameters.numRegions);
        
        // 分配初始區域
        int assignedRegion = i % parameters.numRegions;
        searchers[i].currentRegion = assignedRegion;
        
        // 生成初始投資
        searchers[i].investment = generateRandomSolutionForRegion(parameters.dimension, assignedRegion);
        evaluateSolution(searchers[i].investment);
        
        // 初始化期望值容器
        searchers[i].expectedValues.resize(parameters.numRegions, 0.0);
    }

    // 預先計算一次期望值，供第一代 Determination 使用
    for(int i=0; i<parameters.numSearchers; i++) {
        for(int j=0; j<parameters.numRegions; j++) {
            searchers[i].expectedValues[j] = calculateExpectedValue(i, j);
        }
    }
}

// ==================== Vision Search (核心改良: D-T-E-R) ====================

void SearchEconomicsAlgorithm::visionSearch() {
    
    // 用來統計這一輪各區域被選為 Target 的次數 (用於更新 ta)
    vector<int> targetSelectionCounts(parameters.numRegions, 0);

    // 對每一位搜尋者執行 D-T-E-R 流程
    for (int i = 0; i < parameters.numSearchers; i++) {
        
        // --- 步驟 D: Determination (選擇目標區域) ---
        // 基於 UCB 期望值選擇 Target
        int targetRegionIdx = 0;
        double bestVal = -1.0e9; // 負無限大
        
        // 找出期望值最高的區域
        for (int r = 0; r < parameters.numRegions; r++) {
            // 確保期望值是最新的 (上一輪結尾或初始化時計算的)
            if (searchers[i].expectedValues[r] > bestVal) {
                bestVal = searchers[i].expectedValues[r];
                targetRegionIdx = r;
            }
        }
        
        // 紀錄：該區域被選中一次
        targetSelectionCounts[targetRegionIdx]++;


        // --- 步驟 T: Transition (交叉與突變) ---
        // 策略：只與目標區域交叉 (Targeted Crossover)
        
        // 1. 從目標區域挑選一個 Good (隨機)
        Solution targetGood;
        if (!regions[targetRegionIdx].goods.empty()) {
            uniform_int_distribution<int> dist(0, regions[targetRegionIdx].goods.size() - 1);
            targetGood = regions[targetRegionIdx].goods[dist(randomGenerator)];
        } else {
            // 防呆：如果目標區域沒東西 (理論不應發生)，跟自己區域的最佳解混
            targetGood = regions[searchers[i].currentRegion].regionBest;
        }

        // 2. 執行交叉 (產生 2 個子代)
        Solution offspring1(parameters.dimension, true);
        Solution offspring2(parameters.dimension, true);
        
        uniform_int_distribution<int> pointDist(1, parameters.dimension - 1);
        int point = pointDist(randomGenerator);

        for(int b=0; b<parameters.dimension; b++){
            if(b < point){
                offspring1.binaryPosition[b] = searchers[i].investment.binaryPosition[b];
                offspring2.binaryPosition[b] = targetGood.binaryPosition[b];
            } else {
                offspring1.binaryPosition[b] = targetGood.binaryPosition[b];
                offspring2.binaryPosition[b] = searchers[i].investment.binaryPosition[b];
            }
        }

        // 3. 執行突變 (Exactly One Bit Flip)
        offspring1 = mutation(offspring1);
        offspring2 = mutation(offspring2);


        // --- 步驟 E: Evaluation (評估) ---
        evaluateSolution(offspring1);
        evaluateSolution(offspring2);
        // 此時總評估次數 += 2


        // --- 步驟 R: Replacement (雙重更新) ---
        
        // R1. 投資者更新 (Searcher Update)
        // 邏輯：三者取最優 (原投資, 子代1, 子代2)
        // 並更新 currentRegion 為新解所屬的區域
        
        Solution* bestCandidate = &searchers[i].investment; // 預設原解
        
        if (offspring1.fitness > bestCandidate->fitness) {
            bestCandidate = &offspring1;
        }
        if (offspring2.fitness > bestCandidate->fitness) {
            bestCandidate = &offspring2;
        }
        
        // 如果找到更好的，執行替換
        if (bestCandidate != &searchers[i].investment) {
            searchers[i].investment = *bestCandidate;
            // 投資者移動到新解所在的區域
            int newRegion = (bestCandidate->binaryPosition[0] << 1) | bestCandidate->binaryPosition[1];
            if (newRegion >= 0 && newRegion < parameters.numRegions) {
                searchers[i].currentRegion = newRegion;
            }
        }

        // R2. 區域商品更新 (Region Goods Update)
        // 邏輯：檢查子代屬於哪個區域，嘗試加入該區域
        // se_structures.cpp 的 addGood 已經實作了 "若滿則替換最差" 的邏輯
        // 這符合 "三者(原2+新1) 取最優兩者" 的需求
        
        // 嘗試更新 offspring1
        int r1 = (offspring1.binaryPosition[0] << 1) | offspring1.binaryPosition[1];
        if (r1 >= 0 && r1 < parameters.numRegions) {
            // 加入前可選：檢查是否重複或嚴格大於最差，這裡直接交給 addGood 處理
            regions[r1].addGood(offspring1);
            regions[r1].updateRegionBest();
        }
        
        // 嘗試更新 offspring2
        int r2 = (offspring2.binaryPosition[0] << 1) | offspring2.binaryPosition[1];
        if (r2 >= 0 && r2 < parameters.numRegions) {
            regions[r2].addGood(offspring2);
            regions[r2].updateRegionBest();
        }
    }
    
    // --- 統計數據更新 (ta, tb) ---
    // 根據 UCB 邏輯，ta 應為「被選為 Target 的次數」
    for(int j=0; j<parameters.numRegions; j++) {
        if (targetSelectionCounts[j] > 0) {
            regions[j].ta += targetSelectionCounts[j];
            regions[j].tb = 1; // 被選中，重置冷落計數
            regions[j].totalSearchCount += targetSelectionCounts[j];
        } else {
            regions[j].tb++;   // 沒被選中，冷落計數+1
        }
    }

    // --- 為下一代準備期望值 ---
    // 在所有更新完成後，重新計算期望值，供下一代 Determination 使用
    for(int i=0; i<parameters.numSearchers; i++) {
        for(int j=0; j<parameters.numRegions; j++) {
            searchers[i].expectedValues[j] = calculateExpectedValue(i, j);
        }
    }
}

// ==================== 期望值計算 (UCB + Average Fitness) ====================

double SearchEconomicsAlgorithm::calculateExpectedValue(int searcherIdx, int regionIdx) {
    // 實作您要求的公式：UCB (加法)
    // E = 品質項 + 探索項
    
    // 1. 品質項 (Exploitation): 區域內兩個解的平均結果
    double avgFitness = 0.0;
    if (!regions[regionIdx].goods.empty()) {
        double sumFit = 0.0;
        for(const auto& g : regions[regionIdx].goods) {
            sumFit += g.fitness;
        }
        avgFitness = sumFit / regions[regionIdx].goods.size();
    }
    
    // 正規化品質 (0.0 ~ 1.0)
    double qualityTerm = 0.0;
    if (parameters.dimension > 0) {
        qualityTerm = avgFitness / parameters.dimension;
    }

    // 2. 探索項 (Exploration): UCB
    double explorationTerm = 0.0;
    
    // 計算全域總搜尋次數 (sum of ta)
    double totalPull = 0.0;
    for(const auto& r : regions) {
        totalPull += r.ta;
    }
    
    // 避免除以 0 或 log(0)
    double regionTa = (regions[regionIdx].ta > 0) ? (double)regions[regionIdx].ta : 1.0;
    if (totalPull < 1.0) totalPull = 1.0;

    // C 是探索常數，建議 0.1 ~ 0.5。這裡設 0.2
    // 公式：C * sqrt( ln(Total) / ta )
    double C = 0.2; 
    explorationTerm = C * sqrt( log(totalPull) / regionTa );

    // 3. 結合 (採用加法，因為 UCB 標準是加法)
    return qualityTerm + explorationTerm;
}


// ==================== 輔助與其他 ====================

void SearchEconomicsAlgorithm::marketingResearch() {
    // 由於商品更新已在 Vision Search 中即時完成
    // 這裡主要用於確保統計數據的一致性，或執行額外的清理
    // 目前保持簡單即可
}

void SearchEconomicsAlgorithm::accumulateStats() {
    // 功能已整合至 visionSearch
}

void SearchEconomicsAlgorithm::feedbackToVS() {
    updateRegionStatistics();
}

void SearchEconomicsAlgorithm::updateGoods() {
    // 功能已整合至 visionSearch
}

void SearchEconomicsAlgorithm::transition() {
    // 功能已整合至 visionSearch
}

void SearchEconomicsAlgorithm::evaluation() {
    // 功能已整合至 visionSearch
}

void SearchEconomicsAlgorithm::determination() {
    // 功能已整合至 visionSearch
}

// 保留原有的辅助函数 (Mutation, Crossover, Generate, Evaluate, Stats)
// 這些邏輯不變

Solution SearchEconomicsAlgorithm::mutation(const Solution& solution) {
    Solution mutated = solution;
    if (solution.isBinary) {
        // Exactly One Bit Flip
        uniform_int_distribution<int> bitPos(0, solution.dimension - 1);
        int m = bitPos(randomGenerator);
        mutated.binaryPosition[m] = 1 - mutated.binaryPosition[m];
    }
    return mutated;
}

void SearchEconomicsAlgorithm::evaluateSolution(Solution& solution) {
    if (solution.isBinary) {
        statistics.totalEvaluations++;
        solution.fitness = solution.countOnes();
    } else {
        solution.fitness = 0.0;
    }
}

Solution SearchEconomicsAlgorithm::generateRandomSolutionForRegion(int dimension, int regionIdx) {
    Solution solution(dimension, true);
    solution.binaryPosition[0] = (regionIdx >> 1) & 1;
    solution.binaryPosition[1] = regionIdx & 1;
    uniform_int_distribution<int> bitDist(0, 1);
    for (int i = 2; i < dimension; i++) {
        solution.binaryPosition[i] = bitDist(randomGenerator);
    }
    return solution;
}

void SearchEconomicsAlgorithm::updateGlobalStatistics() {
    Solution currentBest;
    bool foundBest = false;
    for (int i = 0; i < parameters.numSearchers; i++) {
        if (!foundBest || searchers[i].investment.fitness > currentBest.fitness) {
            currentBest = searchers[i].investment;
            foundBest = true;
        }
    }
    for (int j = 0; j < parameters.numRegions; j++) {
        if (!foundBest || regions[j].regionBest.fitness > currentBest.fitness) {
            currentBest = regions[j].regionBest;
            foundBest = true;
        }
    }
    if (foundBest) {
        statistics.updateGlobalBest(currentBest);
    }
    statistics.recordIteration();
}

void SearchEconomicsAlgorithm::updateRegionStatistics() {
    statistics.regionSearchCounts.resize(parameters.numRegions, 0);
    statistics.regionBestFitness.resize(parameters.numRegions, 0.0);
    for (int j = 0; j < parameters.numRegions; j++) {
        statistics.regionSearchCounts[j] = regions[j].ta;
        statistics.regionBestFitness[j] = regions[j].regionBest.fitness;
    }
}

bool SearchEconomicsAlgorithm::shouldTerminate() {
    return (statistics.globalBest.fitness >= parameters.dimension);
}

void SearchEconomicsAlgorithm::printProgress(int iteration) {
    cout << "Iteration " << iteration 
         << " | Best fitness: " << statistics.globalBest.fitness 
         << "/" << parameters.dimension;
    if (statistics.globalBest.isBinary) {
        cout << " | Ones: " << statistics.globalBest.countOnes();
    }
    cout << endl;
}

void SearchEconomicsAlgorithm::printFinalResults() {
    cout << "\n=== Improved SE Algorithm Results ===" << endl;
    cout << "Best fitness: " << statistics.globalBest.fitness << "/" << parameters.dimension << endl;
    cout << "Total evaluations: " << statistics.totalEvaluations << endl;
    cout << "Final iterations: " << statistics.currentIteration << endl;
    
    cout << "\nRegion Statistics (UCB Logic):" << endl;
    for (int j = 0; j < parameters.numRegions; j++) {
        // 顯示最後一代的期望值 (以 Searcher 0 為例)
        double ev = calculateExpectedValue(0, j);
        cout << "Region " << j << ": Targeted " << regions[j].ta 
             << " times (ta), Best Fit: " << regions[j].regionBest.fitness 
             << ", EV: " << fixed << setprecision(4) << ev << endl;
    }
}

// 介面函數保持不變
double SearchEconomicsAlgorithm::getBestFitness() const { return statistics.globalBest.fitness; }
vector<double> SearchEconomicsAlgorithm::getBestPosition() const {
    vector<double> position;
    for (int bit : statistics.globalBest.binaryPosition) position.push_back((double)bit);
    return position;
}
Solution SearchEconomicsAlgorithm::getGlobalBest() const { return statistics.globalBest; }
SEStatistics SearchEconomicsAlgorithm::getStatistics() const { return statistics; }
vector<double> SearchEconomicsAlgorithm::getFitnessHistory() const { return fitnessHistory; }

// F1, F2, F3, Crossover 函數在此版本邏輯中已整合或不再直接使用，保留空殼或刪除皆可
// 為了編譯通過，這裡保留定義但不使用
double SearchEconomicsAlgorithm::calculateF1(const Region& region) { return 0.0; }
double SearchEconomicsAlgorithm::calculateF2(int s, int r) { return 0.0; }
double SearchEconomicsAlgorithm::calculateF3(int r) { return 0.0; }
Solution SearchEconomicsAlgorithm::crossover(const Solution& p1, const Solution& p2) { return p1; } 

// Algorithm Wrapper
void algorithm::RunALG(int dimension, int numSearchers, int maxIterations, int maxVal, int funcNum) {
    int numRegions = 4;
    seAlgorithm.RunSE(dimension, numSearchers, numRegions, maxIterations, -maxVal, maxVal, funcNum);
    bestSolution = seAlgorithm.getGlobalBest();
    bestFitness = seAlgorithm.getBestFitness();
}
double algorithm::get_best_fitness(int& best_idx) const { best_idx = 0; return bestFitness; }
vector<double> algorithm::get_best_position() const { return seAlgorithm.getBestPosition(); }
vector<double> algorithm::get_fitness_history() const { return seAlgorithm.getFitnessHistory(); }