#include <exception>
#include <iostream>

#include <blunder/blunder.hpp>
#include <blunder/utils/scoped_log_timer.hpp>

int main()
{
    try
    {
        Blunder blunder;
        const ScopedLogTimer timer("RenderImage");
        blunder.RenderImage();
    }
    catch (const std::exception& error)
    {
        std::cerr << "Headless render failed: " << error.what() << '\n';
        return 1;
    }

    return 0;
}