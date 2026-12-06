// Nate Newhart - main.cpp

#include <print> // TODO: remove all print includes in whole file and prinlns
#include <iostream>
#include <format>

#include "VerifierBot.h"
#include "EnvLoader.h"

// TODO: timed removal of submissions, after least most submission set a 30 minute timer and after its over remove all submissions

int BotMain()
{
    if (!Env::load())
    {
        std::cerr << "Env load failed" << '\n';
        return -1;
    }
    try
    {
        VerifierBot bot;
        bot.Start();
    }
    catch (const std::exception& e)
    {
        std::cerr << "Startup failed: " << e.what() << '\n';
        return -1;
    }

    return 0;
}

int main()
{
	return BotMain();
}