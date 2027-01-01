#pragma once
// "Asistente": a model of the person's own for the requests the word lists do not understand - one on this computer
// (Ollama) or a service that speaks the same format (POST <address>/chat/completions), with the person's own key. Off until
// it is turned on. It gets the request and one line about what is chosen, nothing else, and it can only answer with the
// orders the assistant knows: they go through limit() and are shown before anything changes, as all the others.
#include <string>

#include "omsi/map_assistant.hpp"

namespace omsi::assistant {

struct Model {
    std::string url;  // "http://localhost:11434/v1"
    std::string name; // "llama3.2"
    std::string key;  // "" : none is sent
};
// What is wrong with that address ("": nothing): only https, or this very computer.
enum class Address { fine, empty, bad, open }; // open: http to somewhere else, where anybody on the way reads it
[[nodiscard]] Address address_of(const std::string& url);

// Everything that is sent, but the key.
[[nodiscard]] std::string model_body(const Model& m, const std::string& request, const std::string& chosen, bool json_mode = true);
// What a model answered, as orders; whatever is not one of them is left out.
[[nodiscard]] Reading read_model(const std::string& answer);

struct ModelSaid {
    Reading reading;
    std::string error; // "": it answered
};
[[nodiscard]] ModelSaid ask_model(const Model& m, const std::string& request, const std::string& chosen); // slow: for a worker

} // namespace omsi::assistant
