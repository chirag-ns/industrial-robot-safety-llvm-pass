#include "llvm/IR/Module.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/Instructions.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Passes/PassPlugin.h"
#include "llvm/Support/raw_ostream.h"

using namespace llvm;

class RobotSafetyPass
    : public PassInfoMixin<RobotSafetyPass>
{
public:

    PreservedAnalyses run(
        Module &M,
        ModuleAnalysisManager &AM)
    {
        for (Function &F : M)
        {
            if (F.isDeclaration())
                continue;

            if (!F.getName().contains("moveRobot"))
                continue;

            bool emergencyStopFound = false;

            for (BasicBlock &BB : F)
            {
                for (Instruction &I : BB)
                {
                    if (auto *Call = dyn_cast<CallBase>(&I))
                    {
                        Function *Called =
                            Call->getCalledFunction();

                        if (Called &&
                            Called->getName() ==
                            "emergency_stop_check")
                        {
                            emergencyStopFound = true;
                        }
                    }
                }
            }

            errs() << "\nFunction: " << F.getName() << "\n";

            if (emergencyStopFound)
                errs() << "SAFE: Emergency stop check found.\n";
            else
                errs() << "WARNING: Emergency stop check missing!\n";
        }

        return PreservedAnalyses::all();
    }
};

extern "C" LLVM_ATTRIBUTE_WEAK
PassPluginLibraryInfo llvmGetPassPluginInfo()
{
    return {
        LLVM_PLUGIN_API_VERSION,
        "RobotSafetyPass",
        LLVM_VERSION_STRING,
        [](PassBuilder &PB)
        {
            PB.registerPipelineParsingCallback(
                [](StringRef Name,
                   ModulePassManager &MPM,
                   ArrayRef<PassBuilder::PipelineElement>)
                {
                    if (Name == "robot-safety")
                    {
                        MPM.addPass(RobotSafetyPass());
                        return true;
                    }

                    return false;
                });
        }
    };
}
