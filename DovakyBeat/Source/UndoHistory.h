#pragma once

#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace dovaky
{
    /** Annuler / retablir par instantanes : on regarde l'etat regulierement (poll) et on note un pas
        quand il a change puis n'a plus bouge (et que la souris est relachee : un potard tourne = un pas).
        Snapshot : copiable et comparable (==). Tout se passe sur le thread message. */
    template <typename Snapshot>
    class UndoHistory
    {
    public:
        explicit UndoHistory (size_t maxStepsToKeep = 40) : maxSteps (maxStepsToKeep) {}

        /** Oublie tout : le prochain poll repart de l'etat du moment. */
        void reset()
        {
            past.clear();
            future.clear();
            current.reset();
            candidate.reset();
            settle = 0;
        }

        /** L'etat du moment ; busy : un geste en cours (souris enfoncee). True si un pas a ete note. */
        bool poll (const Snapshot& now, bool busy)
        {
            if (settle > 0 || ! current.has_value())
            {
                // Juste apres Annuler / Retablir : l'etat remis peut encore bouger un peu (sons recharges)
                settle = settle > 0 ? settle - 1 : 0;
                current = now;
                candidate.reset();
                return false;
            }
            if (now == *current)
            {
                candidate.reset();
                return false;
            }
            const bool stable = candidate.has_value() && *candidate == now;
            candidate = now;
            if (! stable || busy)
                return false;
            commit (now);
            return true;
        }

        bool canUndo() const { return ! past.empty() || candidate.has_value(); }
        bool canRedo() const { return ! future.empty() && ! candidate.has_value(); }
        size_t undoSteps() const { return past.size(); }

        /** L'etat a remettre (rien : pas d'historique). Un changement pas encore note est d'abord note. */
        std::optional<Snapshot> undo (const Snapshot& now)
        {
            if (settle == 0 && current.has_value() && ! (now == *current))
                commit (now);
            if (past.empty() || ! current.has_value())
                return {};
            future.push_back (std::move (*current));
            current = std::move (past.back());
            past.pop_back();
            candidate.reset();
            settle = settlePolls;
            return current;
        }

        /** L'etat a retablir (rien si l'etat a change depuis Annuler : il n'y a plus rien a retablir). */
        std::optional<Snapshot> redo (const Snapshot& now)
        {
            if (settle == 0 && current.has_value() && ! (now == *current))
            {
                commit (now);
                return {};
            }
            if (future.empty() || ! current.has_value())
                return {};
            past.push_back (std::move (*current));
            current = std::move (future.back());
            future.pop_back();
            candidate.reset();
            settle = settlePolls;
            return current;
        }

    private:
        void commit (const Snapshot& now)
        {
            if (current.has_value())
                past.push_back (std::move (*current));
            if (past.size() > maxSteps)
                past.erase (past.begin());
            current = now;
            candidate.reset();
            future.clear();
        }

        static constexpr int settlePolls = 2;
        size_t maxSteps;
        std::vector<Snapshot> past, future;   // le plus recent a la fin
        std::optional<Snapshot> current, candidate;
        int settle = 0;
    };
}
