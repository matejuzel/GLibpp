#pragma once

#include <atomic>
#include <exception>
#include <functional>
#include <future>
#include <thread>
#include <type_traits>
#include <utility>

namespace GLibpp::Host
{

    // Vlakno, ktere vlastni svuj objekt: objekt na nem vznikne, bezi na nem
    // a take na nem zanikne. Zadne jine vlakno na nej nesaha - smi mu jen
    // rict, aby skoncil. Tak zije vykreslovani: backend (budouci OpenGL
    // kontext) ma jedine vlakno od vzniku po zanik.
    //
    // Co se deje na novem vlakne:
    //  1. create()      vytvori objekt a vrati ho jako std::unique_ptr.
    //                   Vyhodi-li, vlakno skonci a waitUntilReady() tu vyjimku
    //                   vyhodi znovu na vlakne, ktere ceka.
    //  2. run(objekt)   telo vlakna. Ma skoncit, jakmile nekdo zavola stop().
    //                   Vyhodi-li, vyjimka se uschova, failed() zacne vracet
    //                   true a rethrowIfFailed() ji po dobehnuti vyhodi znovu.
    //  3. objekt zanikne - porad na tomtez vlakne.
    //  4. onFinished()  zavola se az po zaniku objektu, a to vzdy: i kdyz
    //                   create() nebo run() vyhodily. Ridici vlakno se tak
    //                   dozvi, ze vlakno konci, a nemusi kvuli tomu blokovat
    //                   (napr. ceka na udalost spolu se zpravami okna). Musi
    //                   byt noexcept. Neni to jeste uplny konec vlakna:
    //                   ridici vlakno i potom musi zavolat stopAndJoin, nez
    //                   zrusi cokoli, na co create a run sahaji.
    //
    // stop() rika telu vlakna, aby skoncilo. Vola se z ridiciho vlakna a muze
    // prijit vickrat i driv, nez run() zacal - musi s tim pocitat (napr.
    // Core::RunState::stop).
    //
    // Vlakna: konstruktor, waitUntilReady, failed, stopAndJoin, rethrowIfFailed
    // a destruktor patri JEDNOMU ridicimu vlaknu (tomu, ktere OwnedThread
    // vytvorilo). Vse, na co create, run a stop sahaji, musi OwnedThread
    // prezit; destruktor na vlakno vzdy pocka.
    class OwnedThread
    {

        std::promise<void> readyPromise;
        std::future<void> readyFuture;

        // vyjimka z run(); zapisuje ji vlakno, cte se az po jeho dobehnuti
        std::exception_ptr error;
        std::atomic<bool> runFailed{ false };

        std::function<void()> requestStop;

        // posledni clen: vlakno startuje, az je vsechno ostatni pripravene
        std::thread thread;

    public:

        template <typename Create, typename Run, typename Stop>
        OwnedThread(Create create, Run run, Stop stop)
            : OwnedThread(std::move(create), std::move(run), std::move(stop), []() noexcept {})
        {
        }

        template <typename Create, typename Run, typename Stop, typename Finished>
        OwnedThread(Create create, Run run, Stop stop, Finished onFinished)
            : readyFuture(readyPromise.get_future())
            , requestStop(std::move(stop))
            , thread([this,
                      create = std::move(create),
                      run = std::move(run),
                      onFinished = std::move(onFinished)]() mutable
              {
                  static_assert(std::is_nothrow_invocable_v<Finished&>,
                      "onFinished musi byt noexcept - vola se z destruktoru na konci vlakna");

                  // zavola se jako posledni, az po zaniku objektu, na kazde ceste ven
                  struct AtExit
                  {
                      Finished& finished;

                      ~AtExit()
                      {
                          finished();
                      }
                  } atExit{ onFinished };

                  // objekt patri tomuto vlaknu: vznikne tady a tady i zanikne
                  decltype(create()) object;
                  try
                  {
                      object = create();
                  }
                  catch (...)
                  {
                      readyPromise.set_exception(std::current_exception());
                      return;
                  }
                  readyPromise.set_value();

                  try
                  {
                      run(*object);
                  }
                  catch (...)
                  {
                      error = std::current_exception();
                      runFailed.store(true, std::memory_order_release);
                  }
              })
        {
        }

        OwnedThread(const OwnedThread&) = delete;
        OwnedThread& operator=(const OwnedThread&) = delete;

        // Na vlakno vzdy pocka: std::thread, na ktery nikdo nepockal, by v
        // destruktoru ukoncil cely program.
        ~OwnedThread()
        {
            stopAndJoin();
        }

        // Pocka, az create() dobehne. Kdyz vyhodil, vyhodi tu vyjimku tady.
        // Vola se nejvys jednou.
        void waitUntilReady()
        {
            readyFuture.get();
        }

        // run() skoncil vyjimkou. Da se cist kdykoli; ridici vlakno podle
        // toho pozna, ze ma skoncit taky.
        bool failed() const noexcept
        {
            return runFailed.load(std::memory_order_acquire);
        }

        // Rekne telu vlakna, aby skoncilo, a pocka na nej. Po navratu uz
        // objekt neexistuje. Jde volat opakovane.
        void stopAndJoin() noexcept
        {
            requestStop();
            if (thread.joinable())
            {
                thread.join();
            }
        }

        // Kdyz run() skoncil vyjimkou, vyhodi ji znovu na volajicim vlakne.
        // Predpoklad: vlakno uz dobehlo (po stopAndJoin).
        void rethrowIfFailed()
        {
            if (error)
            {
                std::rethrow_exception(error);
            }
        }
    };

}
