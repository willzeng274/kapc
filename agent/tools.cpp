#include "tools.hpp"

#include <nlohmann/json.hpp>

#include <initializer_list>
#include <string>

namespace agent {
namespace {

using nlohmann::json;

struct Field {
  std::string name;
  json schema;
  bool isNeeded{true};
};

Field optional(Field field) {
  field.isNeeded = false;
  return field;
}

json object(const std::initializer_list<Field>& fields) {
  json schema{{"type", "object"}, {"properties", json::object()}};
  for (const auto& field : fields) {
    schema["properties"][field.name] = field.schema;
    if (field.isNeeded) {
      schema["required"].push_back(field.name);
    }
  }
  return schema;
}

Field text(const char* const name, const char* const description = "") {
  json schema{{"type", "string"}};
  if (*description != '\0') {
    schema["description"] = description;
  }
  return {name, schema};
}
Field number(const char* const name, const char* const description = "") {
  auto field = text(name, description);
  field.schema["type"] = "integer";
  return field;
}
Field choice(const char* const name, const char* const description, const bool usual) {
  auto field = text(name, description);
  field.schema["type"] = "boolean";
  field.schema["default"] = usual;
  return optional(field);
}

json tool(const char* const name, const char* const description,
          const std::initializer_list<Field>& fields) {
  return {{"name", name}, {"description", description}, {"inputSchema", object(fields)}};
}

} // namespace

json tools(const bool withPorts) {
  const auto device = text("device", "Name or id");
  const Field steps{
      "steps",
      {{"type", "array"},
       {"items",
        object(
            {optional({"click", object({number("x"), number("y"),
                                        optional(text("button", "left, right or middle")),
                                        optional(number("times", "2 for a double click"))})}),
             optional({"move", object({number("x"), number("y")})}),
             optional({"drag", object({number("x"), number("y"), number("to_x"), number("to_y")})}),
             optional({"scroll", object({number("x"), number("y"),
                                         optional(number("down", "Steps, negative for up")),
                                         optional(number("right"))})}),
             optional(text("write", "Text at the cursor. A new line presses enter")),
             optional(text("press", "Keys together, like enter or cmd+shift+t"))})}}};

  auto all = json::array(
      {tool("devices",
            "Lists the devices, and what each allows. With ask, a person there is asked when you "
            "try. One that sleeps shows as offline after 15 seconds.",
            {}),
       tool("look",
            "Takes a picture of the screen. With part, only of that place in the last whole one, "
            "which is cheaper and can be sharper.",
            {device, optional(number("screen", "From devices. The last one if left out")),
             optional(
                 {"part", object({number("x"), number("y"), number("width"), number("height")})})}),
       tool(
           "use",
           "Does steps on the screen in order, one thing in each, and returns a picture once it is "
           "calm. Give all steps at once that do not depend on what the ones before show.",
           {device, steps}),
       tool("stop", "Stops using a device now. Happens by itself after a minute.", {device}),
       tool("run",
            "Runs a command in the person's shell there, PowerShell on Windows. It goes on when "
            "this comes back before its end. What it leaves in the background ends with it. The "
            "last 1 MB of output is kept for a day.",
            {device, optional(text("command", "Leave it out to read more of the one with the id")),
             optional(text("folder", "Home if left out")),
             optional(number("wait", "Seconds, 0 to 60. 30 if left out")),
             optional(text("id", "Hexadecimal. The same one never runs twice, so choose one if you "
                                 "may have to send this again")),
             optional(number("from", "Read on from there"))}),
       tool("end_command", "Stops a command and all that it started.", {device, text("id")}),
       tool("invite",
            "Makes an invitation for a new device, which the person opens there. Works once, for "
            "an hour.",
            {}),
       tool("share",
            "Lets someone else's agent use a device too, with at most your own rights there.",
            {device, text("invitation", "From invite of the other agent"),
             choice("screen", "See the screen", true),
             choice("input", "Use mouse and keyboard", true),
             choice("commands", "Run commands", false),
             optional(number("hours", "Until it ends. Never if left out"))}),
       tool("forget", "Removes a device, and whoever you shared it with.", {device})});
  if (withPorts) {
    all.push_back(tool(
        "open_port",
        "Makes a port on the device's localhost lead to one on yours, to show the person what you "
        "run, or for a sign-in in their browser that returns to localhost. Your program has to "
        "run already. Someone there is asked once for each port.",
        {device, number("port", "Yours, from 1024"),
         optional(number("port_there", "The same if left out")),
         text("what", "What it is for, in words the person understands"),
         optional(number("minutes", "Closes after so long without use. 10 if left out"))}));
    all.push_back(tool("close_port", "Closes a port there.", {device, number("port_there")}));
  }
  return all;
}

} // namespace agent
