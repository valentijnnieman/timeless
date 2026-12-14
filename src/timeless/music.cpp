#include "timeless/music.hpp"

#include "timeless/systems/sound_system.hpp"

#include <algorithm>
#include <cctype>
#include <iostream>
#include <sstream>

#include <json.hpp>
#include <tokkel/scales.hpp>

Score parse_score(const std::string &text, const std::string &name) {
  Score score;
  const std::size_t first = text.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) {
    std::cerr << "[TIMELESS] music " << name << ": empty, or not found" << std::endl;
    return score;
  }

  if (text[first] == '{') {
    const nlohmann::json parsed = nlohmann::json::parse(text, nullptr, false);
    const auto is_part = [](const nlohmann::json &part) {
      return part.is_object() && part.contains("score") && part["score"].is_array();
    };
    const bool has_parts = !parsed.is_discarded() && parsed.contains("parts") &&
                           parsed["parts"].is_object() &&
                           (is_part(parsed["parts"].value("moderato", nlohmann::json())) ||
                            is_part(parsed["parts"].value("allegro", nlohmann::json())) ||
                            is_part(parsed["parts"].value("presto", nlohmann::json())));
    if (parsed.is_discarded() || !(is_part(parsed) || has_parts)) {
      std::cerr << "[TIMELESS] music " << name << ": not a score" << std::endl;
      return score;
    }
    // "synth" is what the key was called first.
    const std::string instrument =
        parsed.value("instrument", parsed.value("synth", std::string("StringSynth")));
    if (parsed.contains("instruments") && parsed["instruments"].is_object()) {
      for (const auto &[instrument_name, settings] : parsed["instruments"].items()) {
        if (!settings.is_object())
          continue;
        for (const auto &[parameter, value] : settings.items()) {
          std::string key = parameter;
          key[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(key[0])));
          if (value.is_number() || value.is_boolean()) {
            score.instruments[instrument_name][key] = value.get<float>();
            continue;
          }
          // Tokkel's settings by name (tokkel/scales.hpp): "tokkel_mode":
          // "key_fifths", "tokkel_root": "D", "tokkel_scale": "minor".
          const std::string text = value.is_string() ? value.get<std::string>() : std::string();
          const int named = !value.is_string()     ? -1
                            : key == "Tokkel_mode"  ? tokkel::tokkel_mode_index(text)
                            : key == "Tokkel_root"  ? tokkel::pitch_class(text)
                            : key == "Tokkel_scale" ? tokkel::scale_index(text)
                                                    : -1;
          if (named < 0) {
            std::cerr << "[TIMELESS] music " << name << ": " << instrument_name << "'s \""
                      << parameter << "\" can't be " << value.dump() << std::endl;
            continue;
          }
          score.instruments[instrument_name][key] = static_cast<float>(named);
        }
      }
    }
    // The beats of `part`'s "score", its notes on `default_instrument`
    // unless they say otherwise.
    const auto read_beats = [](const nlohmann::json &part, const std::string &default_instrument) {
      std::vector<Beat> beats;
      for (const auto &beat : part["score"]) {
        Beat notes;
        for (const auto &entry : beat) {
          ScoreNote note;
          note.name = entry.value("note", entry.value("event", std::string()));
          if (note.name.empty())
            continue;
          note.instrument = entry.value("instrument", entry.value("synth", default_instrument));
          note.at = std::clamp(entry.value("at", 0.0f), 0.0f, 1.0f);
          note.length = std::max(entry.value("length", 0.0f), 0.0f);
          note.velocity = std::clamp(entry.value("velocity", 1.0f), 0.0f, 1.0f);
          notes.push_back(note);
        }
        beats.push_back(std::move(notes));
      }
      return beats;
    };
    if (is_part(parsed))
      score.beats = read_beats(parsed, instrument);
    // The optional parts, each a score of its own: its own "score", an
    // "instrument" of its own or the score's, and when it plays.
    score.use_parts = parsed.value("use_parts", true);
    if (has_parts) {
      const nlohmann::json &parts = parsed["parts"];
      const auto read_part = [&](const char *part_name, ScorePart &into) {
        const nlohmann::json part = parts.value(part_name, nlohmann::json());
        if (!is_part(part))
          return;
        into.beats = read_beats(part, part.value("instrument", instrument));
        into.starts = part.value("starts", std::string());
      };
      read_part("moderato", score.moderato);
      read_part("allegro", score.allegro);
      read_part("presto", score.presto);
    }
    return score;
  }

  std::istringstream lines(text);
  std::string line;
  while (std::getline(lines, line)) {
    std::istringstream names(line);
    Beat notes;
    std::string note_name;
    while (names >> note_name) {
      ScoreNote note;
      note.name = note_name;
      notes.push_back(note);
    }
    score.beats.push_back(std::move(notes));
  }
  return score;
}

Score loop_score(const Score &score, int ticks) {
  Score looped = score;
  while (!score.beats.empty() && static_cast<int>(looped.beats.size()) < ticks)
    looped.beats.insert(looped.beats.end(), score.beats.begin(), score.beats.end());
  return looped;
}

std::vector<PartStart> part_starts(const Score &score,
                                   const std::function<int(const std::string &)> &tick_of,
                                   const std::string &name) {
  const std::pair<const char *, const ScorePart *> parts[] = {
      {"moderato", &score.moderato}, {"allegro", &score.allegro}, {"presto", &score.presto}};
  std::vector<PartStart> starts; // in part order until sorted
  if (!score.use_parts)
    return starts;
  for (const auto &[part_name, part] : parts) {
    if (part->beats.empty() || part->starts.empty())
      continue;
    int tick = -1;
    bool names_part = false;
    for (const PartStart &earlier : starts)
      if (earlier.name == part->starts) {
        tick = earlier.tick + static_cast<int>(earlier.beats->size());
        names_part = true;
      }
    if (!names_part)
      tick = tick_of(part->starts);
    if (tick < 0) {
      std::cerr << "[TIMELESS] music " << name << ": part \"" << part_name << "\" starts \""
                << part->starts << "\", which "
                << (names_part ? "never starts itself" : "isn't a part before it, or doesn't happen")
                << ", so it doesn't play" << std::endl;
      continue;
    }
    starts.push_back({part_name, tick, &part->beats});
  }
  // The music only moves on: a part starting once a later one has (allegro
  // after moderato, when the crime brought presto in first) never plays.
  for (std::size_t i = 0; i < starts.size();) {
    bool overtaken = false;
    for (std::size_t later = i + 1; later < starts.size(); later++)
      overtaken = overtaken || starts[later].tick <= starts[i].tick;
    if (overtaken)
      starts.erase(starts.begin() + i);
    else
      i++;
  }
  // Stable: on the same tick the later part stays last, and plays.
  std::stable_sort(starts.begin(), starts.end(),
                   [](const PartStart &a, const PartStart &b) { return a.tick < b.tick; });
  return starts;
}

std::vector<Beat> arrange_score(const Score &score, const std::vector<PartStart> &starts, int ticks) {
  std::vector<Beat> beats(std::max(ticks, 0));
  for (int i = 0; i < static_cast<int>(beats.size()); i++) {
    if (!score.beats.empty())
      beats[i] = score.beats[i % score.beats.size()];
    for (const PartStart &start : starts)
      if (i >= start.tick)
        beats[i] = (*start.beats)[(i - start.tick) % start.beats->size()];
  }
  return beats;
}

void apply_instruments(SoundSystem &sound, const Score &score) {
  for (const auto &[instrument, settings] : score.instruments)
    for (const auto &[parameter, value] : settings)
      sound.set_parameter(instrument, parameter, value);
}

void play_beat(SoundSystem &sound, const Beat &beat, bool reverse,
               float seconds_per_tick) {
  for (const ScoreNote &note : beat) {
    const float end = std::min(note.at + note.length, 1.0f);
    const float place = reverse ? 1.0f - end : note.at;
    const float delay = std::clamp(place, 0.0f, 1.0f) * seconds_per_tick;
    // The note's length is how long it rings; without one, the instrument decides.
    const float sustain = note.length > 0.0f ? note.length * seconds_per_tick : 0.95f;

    if (!sound.play_synth(note.name, note.instrument, note.velocity, sustain, delay, seconds_per_tick))
      sound.play_sample(note.name, delay, note.velocity);
  }
}
