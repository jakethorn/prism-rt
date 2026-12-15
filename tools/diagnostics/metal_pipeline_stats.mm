// Prints the compute pipeline figures Metal reports for metallibs from the
// PrismRT Metal kernel cache (<cache>/metal/*.metallib), one JSON object per
// line. The pipeline is built as the Metal device builds it: the library's
// first function, default compute pipeline options.
//
// Metal does not report register counts or spills. maxTotalThreadsPerThreadgroup
// is the smaller of the kernel's declared threadgroup size (numthreads, which
// the shader converter keeps) and what its register use allows, so it only
// shows register pressure that limits a threadgroup below the declared size;
// staticThreadgroupMemoryLength is the kernel's threadgroup memory.
//
//   clang++ -std=c++17 -fobjc-arc metal_pipeline_stats.mm -framework Metal -framework Foundation -o stats
//   stats <file.metallib>...

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <cstdio>

int main(int argc, char** argv)
{
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        if (!device) {
            std::fprintf(stderr, "no Metal device\n");
            return 1;
        }
        int failures = 0;
        for (int i = 1; i < argc; ++i) {
            NSString* path = [NSString stringWithUTF8String:argv[i]];
            NSError* error = nil;
            id<MTLLibrary> library = [device newLibraryWithURL:[NSURL fileURLWithPath:path] error:&error];
            if (!library) {
                std::fprintf(stderr, "%s: %s\n", argv[i], error.localizedDescription.UTF8String);
                ++failures;
                continue;
            }
            NSString* name = library.functionNames.firstObject;
            id<MTLFunction> function = [library newFunctionWithName:name];
            id<MTLComputePipelineState> state = [device newComputePipelineStateWithFunction:function error:&error];
            if (!state) {
                std::fprintf(stderr, "%s: %s\n", argv[i], error.localizedDescription.UTF8String);
                ++failures;
                continue;
            }
            NSDictionary* attributes = [[NSFileManager defaultManager] attributesOfItemAtPath:path error:nil];
            std::printf("{\"file\": \"%s\", \"function\": \"%s\", \"bytes\": %llu, "
                        "\"maxTotalThreadsPerThreadgroup\": %lu, \"threadExecutionWidth\": %lu, "
                        "\"staticThreadgroupMemoryLength\": %lu, \"deviceMaxThreadsPerThreadgroup\": %lu, "
                        "\"device\": \"%s\"}\n",
                        path.lastPathComponent.UTF8String, name.UTF8String,
                        (unsigned long long)[attributes fileSize], (unsigned long)state.maxTotalThreadsPerThreadgroup,
                        (unsigned long)state.threadExecutionWidth, (unsigned long)state.staticThreadgroupMemoryLength,
                        (unsigned long)device.maxThreadsPerThreadgroup.width, device.name.UTF8String);
        }
        return failures ? 1 : 0;
    }
}
