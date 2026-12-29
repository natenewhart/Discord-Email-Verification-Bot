// Nate Newhart - main.cpp

#include <print>
#include <cstdio>

#include "Exceptions.h"
#include "VerifierBot.h"
#include "EnvLoader.h"

int BotMain()
{
    if (!Env::load(".env"))
    {
        std::println(stderr, "ERROR: Failed to load the .env file.\nThe bot needs a file named \".env\" in the same folder as the .exe.");
        return -1;
    }
    try
    {
        VerifierBot bot;
        bot.Start();
    }
    catch (...)
    {
        std::println(stderr, "Startup failed: {}", Exceptions::describe());
        return -1;
    }

    return 0;
}

int main()
{
	return BotMain();
}