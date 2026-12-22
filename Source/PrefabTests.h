#pragma once
#include "Prefabs.h"
#include "Component.h"
#include <stdexcept>

inline void PrefabTest()
{
    using Json = Prefabs::Json;
    auto require = [](bool ok,const char* why){if (!ok) throw std::runtime_error(why);};
    auto node = [](std::string id) {
        return Json{{"UUID",id},{"Name",id},{"Components",Json::array()}};
    };
    auto child = node("child");
    child["Parent_UUID"] = "root";
    auto asset = Json::array({node("root"),child});
    auto fields = Json{{"target",{{"reference",true},{"value",Json::array({"child","behaviour"})}}}};
    auto entry = Json{{"className","Probe"},{"assetId","asset"},{"enabled",true},{"instanceId","behaviour"},{"fields",fields}};
    asset[0]["Components"].push_back({{"UUID","scripts"},{"Type",SCRIPT},{"Active",true},{"Entries",Json::array({entry})}});
    Prefabs::validate(asset);
    auto a = Prefabs::instance("weapon",asset,"scene");
    auto b = Prefabs::instance("weapon",asset,"scene");
    auto& script = a[0]["Components"][0]["Entries"][0];
    require(a[0]["UUID"]!=b[0]["UUID"] && a[1]["UUID"]!=b[1]["UUID"],"Prefab spawn reused an ID");
    require(script["fields"]["target"]["value"]==Json::array({a[1]["UUID"],script["instanceId"]}),"Prefab did not rebind internal references");
    auto scene = Json::array({node("scene"),a[0],a[1],b[0],b[1]});
    scene[1]["Name"]="Custom";
    scene[2]["Layer"]=7;
    asset[0]["Name"]="Updated";
    asset[1]["Name"]="Updated child";
    auto reader = [&](const std::string&) { return asset; };
    Prefabs::refresh(scene,true,reader);
    require(scene.at(1).at("Name")=="Custom" && scene.at(3).at("Name")=="Updated" &&
        scene.at(2).at("Layer")==7 && scene.at(2).at("Name")=="Updated child","Prefab merge lost an override or source update");
    auto local = Prefabs::subtree(scene,a[0]["UUID"]);
    auto applied = Prefabs::sourceFor(local);
    require(applied[0]["UUID"]=="root" && applied[1]["UUID"]=="child" &&
        applied[0]["Components"][0]["Entries"][0]["fields"]==fields,"Apply failed to restore source identifiers");
    applied[0]["Components"][0]["Entries"][0]["fields"]["target"]["value"]="outside";
    bool rejected=false;
    try { Prefabs::validate(applied); } catch (const std::exception&) {rejected=true;}
    require(rejected,"Prefab accepted an external scene reference");
    auto outer = Json::array({node("soldier"),a[0],a[1]});
    outer[1]["Parent_UUID"]="soldier";
    auto nested = [&](const std::string& id) {return id=="soldier"?outer:asset;};
    auto resolved = Prefabs::resolve("soldier",nested);
    require(resolved.at(2).at("Name")=="Updated child","Nested source did not refresh");
    outer[1]["Prefab"]["Asset"]="soldier";
    rejected=false;
    try { Prefabs::resolve("soldier",nested); } catch (const std::exception&) {rejected=true;}
    require(rejected,"Circular prefab dependency accepted");
    auto external = Json::array({node("scene"),a[0],a[1]});
    external[0]["Components"]=external[1]["Components"];
    external[1]["Components"]=Json::array();
    asset[0]["Components"]=Json::array();
    asset.erase(1);
    Prefabs::refresh(external,true,reader);
    require(external.size()==3 && external[1]["Prefab"].contains("Warning"),"Removed child lost an incoming scene reference");
    scene[1]["Components"]=Json::array();
    scene[3]["Components"]=Json::array();
    Prefabs::refresh(scene,true,reader);
    require(scene.size()==4 && scene[1]["Prefab"].contains("Warning") && scene[2]["Layer"]==7,
        "Prefab removal did not preserve the edited descendant or remove the untouched one");
    auto linked = Json::array({node("scene"),a[0],a[1]});
    Prefabs::refresh(linked,false,[](const std::string&)->Json {throw std::runtime_error("Missing");});
    require(linked[1]["Prefab"].contains("Missing") && linked.size()==3,"Missing prefab damaged its saved instance");
    puts("PASS prefab links, identity, overrides, nested sources, dependency cycles and missing sources");
}
