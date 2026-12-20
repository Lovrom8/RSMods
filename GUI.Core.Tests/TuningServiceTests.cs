using Newtonsoft.Json.Linq;
using RSMods.SetAndForget;
using RSMods.SetAndForget.Models;

namespace RSMods.Core.Tests;

public sealed class TuningServiceTests
{
    [Fact]
    public void Load_DeserializesBundledFrameworkNewtonsoftJsonOnNet8()
    {
        using var temporary = new TemporaryDirectory();
        string tuningPath = temporary.File("tuning.database.json");
        File.WriteAllText(tuningPath, """
            {
              "Static": {
                "TuningDefinitions": {
                  "Standard": {
                    "UIName": "$[36970]E Standard",
                    "Strings": {
                      "string0": 0,
                      "string1": 0,
                      "string2": 0,
                      "string3": 0,
                      "string4": 0,
                      "string5": 0
                    }
                  }
                }
              }
            }
            """);

        var service = new TuningService();

        service.Load(tuningPath);

        Assert.Equal("$[36970]E Standard", service.Tunings["Standard"].UIName);
        Assert.Equal(0, service.Tunings["Standard"].Strings["string5"]);
    }

    // Three tunings in the order A, B, C, plus a Tuner section the service doesn't own.
    private const string ThreeTunings = """
        {
          "Static": {
            "Tuner": { "Entries": [ { "Name": "EStandard" } ] },
            "TuningDefinitions": {
              "A": { "UIName": "$[1]A", "Strings": { "string0": 0, "string1": 0, "string2": 0, "string3": 0, "string4": 0, "string5": 0 } },
              "B": { "UIName": "$[2]B", "Strings": { "string0": -2, "string1": 0, "string2": 0, "string3": 0, "string4": 0, "string5": 0 } },
              "C": { "UIName": "$[3]C", "Strings": { "string0": -1, "string1": -1, "string2": -1, "string3": -1, "string4": -1, "string5": -1 } }
            }
          }
        }
        """;

    private static TuningService LoadThreeTunings(TemporaryDirectory temporary, out string tuningPath)
    {
        tuningPath = temporary.File("tuning.database.json");
        File.WriteAllText(tuningPath, ThreeTunings);
        var service = new TuningService();
        service.Load(tuningPath);
        return service;
    }

    // The definition names in the order the saved file lists them.
    private static List<string> FileOrder(string tuningPath) =>
        ((JObject)JObject.Parse(File.ReadAllText(tuningPath))["Static"]!["TuningDefinitions"]!)
            .Properties().Select(property => property.Name).ToList();

    [Fact]
    public void Move_ChangesTheOrderTheFileIsSavedIn()
    {
        using var temporary = new TemporaryDirectory();
        TuningService service = LoadThreeTunings(temporary, out string tuningPath);

        Assert.True(service.Move("C", -1));
        service.Save(tuningPath);

        Assert.Equal(["A", "C", "B"], FileOrder(tuningPath));
        var reloaded = new TuningService();
        reloaded.Load(tuningPath);
        Assert.Equal(["A", "C", "B"], reloaded.Tunings.Keys);
        Assert.Equal(-1, reloaded.Tunings["C"].Strings["string5"]);
    }

    [Fact]
    public void Move_StopsAtTheEnds()
    {
        using var temporary = new TemporaryDirectory();
        TuningService service = LoadThreeTunings(temporary, out _);

        Assert.False(service.CanMove("A", -1));
        Assert.False(service.CanMove("C", 1));
        Assert.False(service.CanMove("A", 2));
        Assert.False(service.CanMove("Missing", 1));
        Assert.True(service.CanMove("A", 1));
        Assert.True(service.CanMove("C", -1));

        Assert.False(service.Move("A", -1));
        Assert.False(service.Move("C", 1));
        Assert.Equal(["A", "B", "C"], service.Tunings.Keys);
    }

    [Fact]
    public void Append_AfterARemoveGoesLast()
    {
        using var temporary = new TemporaryDirectory();
        TuningService service = LoadThreeTunings(temporary, out _);
        var definition = new TuningDefinitionInfo
        {
            UIName = "$[4]D",
            Strings = new Dictionary<string, int> { ["string0"] = -2, ["string1"] = -2, ["string2"] = -2, ["string3"] = -2, ["string4"] = -2, ["string5"] = -2 }
        };

        service.Tunings.Remove("A");
        service.Append("D", definition);

        Assert.Equal(["B", "C", "D"], service.Tunings.Keys);
        Assert.Throws<ArgumentException>(() => service.Append("D", definition));
    }

    [Fact]
    public void Save_AfterAMoveKeepsTheRestOfTheFile()
    {
        using var temporary = new TemporaryDirectory();
        TuningService service = LoadThreeTunings(temporary, out string tuningPath);

        service.Move("A", 1);
        service.Save(tuningPath);

        JObject root = JObject.Parse(File.ReadAllText(tuningPath));
        Assert.Equal("EStandard", (string?)root["Static"]!["Tuner"]!["Entries"]![0]!["Name"]);
    }
}
