#pragma once

// Legacy JavaScript names operating on authored native nodes. Draft trees
// are assembled in memory and committed once, including large heliostat fields.
inline constexpr char NativeScriptSceneBootstrap[] = R"JS(
(function (global) {
    "use strict";
    const api = global.__tonatiuhppHeadlessApi;
    let generation = 0;
    const defaults = Object.create(null);
    function schema(type) {
        if (!defaults[type]) defaults[type] = api.scriptDefaults(type);
        return defaults[type];
    }
    function fail(message) { throw new Error(message); }
    function identifier(value) {
        value = String(value);
        if (!/^[A-Za-z_][A-Za-z0-9_-]*$/.test(value)) fail("Invalid node name: " + value);
        return value;
    }
    const factories = {
        shapeRT: ["ShapePlanar","ShapeParabolic","ShapeSphere","ShapeCylinder","ShapeCone","ShapeCube","ShapeElliptic","ShapeHyperbolic","ShapeMesh","ShapeFunctionXYZ","ShapeFunctionZ","ShapeMapN"],
        profileRT: ["ProfileBox","ProfileRectangular","ProfileCircular","ProfileRegular","ProfileTriangle","ProfilePolygon"],
        materialRT: ["MaterialAbsorber","MaterialSpecular","MaterialFresnelUnpolarized","MaterialRough","MaterialVirtual","MaterialTransparent"],
        armature: ["TrackerArmature1A","TrackerArmature2A","TrackerArmature2AwD"],
        shape: ["SunShapePillbox","SunGaussian","SunBuie"],
        transmission: ["AirVacuum","AirExponential","AirMirval","AirPolynomial"]
    };
    const aliases = {"one-axis":"TrackerArmature1A","two-axes":"TrackerArmature2A",
        "two-axes with drives":"TrackerArmature2AwD","Fresnel (unpolarized)":"MaterialFresnelUnpolarized",
        "Pillbox":"SunShapePillbox","Gaussian":"SunGaussian","Buie":"SunBuie"};
    function factory(part,name) {
        const types = factories[part];
        const type = types.find(t => t === name || t === aliases[name] ||
            t.replace(/^(Shape|Profile|Material|Air)/,"") === name);
        if (!type) fail("Unknown " + part + " factory: " + name);
        return type;
    }
    function typeOf(text) { return String(text).split("{")[0].trim(); }
    function rawValue(type,key,value) {
        const initial = schema(type)[key];
        if (initial === undefined) fail("Unknown field " + type + "." + key);
        const str = String(value).trim();
        if (initial[0] === '"') {
            if (/[\u0000-\u001f]/.test(String(value))) fail("Invalid control character in " + key);
            return JSON.stringify(String(value));
        }
        if (initial.endsWith(" {}")) fail("Use a component factory to set " + key);
        if (initial[0] === "[") {
            if (!/^\[[^{}"\[\]#]*\]$/.test(str)) fail("Invalid list: " + key);
            return str;
        }
        const tokens = str.split(/\s+/);
        if (tokens.length !== initial.trim().split(/\s+/).length ||
            !tokens.every(t => /^[A-Za-z0-9_+./-]+$/.test(t))) fail("Invalid field value: " + key);
        return initial === "TRUE" || initial === "FALSE" ? str.toUpperCase() : str;
    }
    function Node(type,name) {
        this.type = type || "TSeparatorKit";
        this.name = name || "Script";
        this.fields = Object.create(null);
        this.parts = Object.create(null);
        this.children = [];
        this.childNames = new Set();
        this.parent = null;
        this.live = null;
    }
    function ensure() { if (!api.scriptHasScene()) api.scriptClear(); }
    function liveNode(type,url,path,owner) {
        const n = new Node(type,url.split("/").pop());
        n.live = {url:url,path:path,owner:owner,epoch:generation};
        return n;
    }
    Node.prototype.check = function() {
        if (this.live && this.live.epoch !== generation) fail("Node belongs to a previous document.");
    };
    Node.prototype.getScene = function() { ensure(); return liveNode("TSceneKit","","","TSceneKit"); };
    Node.prototype.getRoot = function() { ensure(); return liveNode("TSeparatorKit","//Node","","TSeparatorKit"); };
    Node.prototype.setName = function(name) {
        this.check(); name = identifier(name);
        if (this.live) {
            if (this.live.path || !this.live.url) fail("Cannot rename a component or world.");
            api.scriptRename(this.live.url,name);
            this.live.url = this.live.url.slice(0,this.live.url.lastIndexOf("/")+1)+name;
        }
        if (this.parent && !this.live && name!==this.name) {
            if (this.parent.childNames.has(name)) fail("Duplicate sibling: "+name);
            this.parent.childNames.delete(this.name);
            this.parent.childNames.add(name);
        }
        this.name = name;
    };
    Node.prototype.getPart = function(path) {
        this.check();
        path = String(path || "");
        if (!path) return 0;
        const names = path.split(".");
        let node = this;
        for (const key of names) {
            if (node.type === "TSceneKit" && key === "world") {
                node = liveNode("WorldKit","","","WorldKit"); continue;
            }
            if (node.type === "TSceneKit" && key === "group") { node = node.getRoot(); continue; }
            if (node.live) {
                const l=node.live, next=l.path ? l.path+"."+key : key;
                const text=api.scriptPart(l.url,l.owner,next);
                node=liveNode(typeOf(text),l.url,next,l.owner);
            } else {
                if (!node.parts[key]) {
                    const value=schema(node.type)[key];
                    if (!value || !value.endsWith(" {}")) return 0;
                    node.parts[key]=new Node(typeOf(value));
                }
                node=node.parts[key];
            }
        }
        return node;
    };
    Node.prototype.setParameter = function(key,value) {
        this.check(); key=String(key);
        if (this.type === "TSeparatorKit") return this.getPart("transform").setParameter(key,value);
        if ((this.type === "SunKit" && key === "shape") || (this.type === "AirKit" && key === "transmission")) {
            return this.replacePart(key,new Node(factory(key,String(value))));
        }
        const raw=rawValue(this.type,key,value);
        if (this.live) {
            if (this.shared) fail("Shared armature edits after insertion are not yet supported.");
            const l=this.live;
            api.scriptChange(l.url,l.owner,l.path,key,raw);
        } else this.fields[key]=raw;
    };
    Node.prototype.getParameter = function(key) {
        this.check(); key=String(key);
        if (this.type === "TSeparatorKit") return this.getPart("transform").getParameter(key);
        let value=this.fields[key] === undefined ? schema(this.type)[key] : this.fields[key];
        if (this.live) {
            const l=this.live;
            value=api.scriptValue(l.url,l.owner,l.path,key);
        }
        if (value === undefined) fail("Unknown field: " + key);
        return value[0] === '"' ? JSON.parse(value) : value;
    };
    function serialization(root) {
        const occurrences=new Map(), reserved=new Set();
        function visit(node) {
            occurrences.set(node,(occurrences.get(node)||0)+1);
            if (node.name) reserved.add(node.name);
            if (occurrences.get(node)>1) return;
            for (const key of Object.keys(node.parts)) visit(node.parts[key]);
            for (const child of node.children) visit(child);
        }
        visit(root);
        return {counts:occurrences,names:new Map(),reserved:reserved,next:1,prefix:root.name};
    }
    function component(node,state) {
        if (state.counts.get(node)>1) {
            if (state.names.has(node)) return "USE "+state.names.get(node);
            let name;
            do { name="ScriptSharedArmature_"+state.prefix+"_"+state.next++; } while(state.reserved.has(name));
            state.names.set(node,name); state.reserved.add(name);
            return "DEF "+name+" "+node.type+" "+node.body(state);
        }
        return node.type+" "+node.body(state);
    }
    Node.prototype.body = function(state) {
        state=state||serialization(this);
        const out=[];
        for (const key of Object.keys(this.fields)) out.push(key+" "+this.fields[key]);
        for (const key of Object.keys(this.parts)) out.push(key+" "+component(this.parts[key],state));
        if (this.type === "TSeparatorKit") out.push("group Group {"+this.children.map(n=>"DEF "+identifier(n.name)+" "+n.type+" "+n.body(state)).join("\n")+"}");
        return "{\n"+out.join("\n")+"\n}";
    };
    Node.prototype.replacePart = function(key,node) {
        this.check();
        if (this.live) {
            const l=this.live;
            api.scriptReplacePart(l.url,l.owner,l.path,key,node.type+" "+node.body());
            return this.getPart(key);
        }
        this.parts[key]=node; return node;
    };
    Node.prototype.setPart = function(key,node) {
        if (this.type !== "TrackerKit" || key !== "armature" || !(node instanceof Node) ||
            !factories.armature.includes(node.type)) fail("setPart requires a tracker armature.");
        if (node.live) fail("Sharing a live armature is not yet supported; construct a detached armature.");
        this.replacePart(key,node);
    };
    Node.prototype.add = function(type,name) {
        this.check();
        if (this.type !== "TSeparatorKit") fail("Children require a group.");
        const base=identifier(name || (type === "TShapeKit" ? "Shape" : type === "TrackerKit" ? "Tracker" : "Node"));
        let unique=base, i=1;
        if (this.live) {
            const l=this.live;
            const occupied=api.listSceneNodes().map(row=>row.url);
            while (occupied.includes(l.url+"/"+unique)) unique=base+"_"+i++;
            api.scriptInsert(l.url,unique,type,"{}");
            return liveNode(type,l.url+"/"+unique,"",type);
        }
        while (this.childNames.has(unique)) unique=base+"_"+i++;
        const n=new Node(type,unique); n.parent=this; this.children.push(n); this.childNames.add(unique); return n;
    };
    Node.prototype.createNode=function(name){return this.add("TSeparatorKit",name);};
    Node.prototype.createShape=function(){return this.add("TShapeKit");};
    Node.prototype.createTracker=function(){return this.add("TrackerKit");};
    Node.prototype.insertSurface=function(name) {
        if (this.type !== "TShapeKit") fail("Surface requires a shape kit.");
        const type=factory("shapeRT",String(name));
        const profile=api.scriptProfile(type);
        if (this.live) {
            const l=this.live;
            api.scriptReplaceShape(l.url,type,profile);
            return this.getPart("shapeRT");
        }
        const p=new Node(typeOf(profile));
        const fields=api.scriptReadFields(profile);
        for (const key of Object.keys(fields)) p.fields[key]=fields[key];
        this.parts.profileRT=p;
        return this.replacePart("shapeRT",new Node(type));
    };
    Node.prototype.insertProfile=function(name){return this.replacePart("profileRT",new Node(factory("profileRT",String(name))));};
    Node.prototype.insertMaterial=function(name){return this.replacePart("materialRT",new Node(factory("materialRT",String(name))));};
    Node.prototype.insertArmature=function(name){return this.replacePart("armature",new Node(factory("armature",String(name))));};
    Node.prototype.FindInterception=function(surface,rays){return api.scriptInterception(String(surface),rays,false);};
    function bind(node,url,path,owner) {
        if (node.live) { node.shared=true; return; }
        node.live={url:url,path:path,owner:owner,epoch:generation};
        for (const key of Object.keys(node.parts))
            bind(node.parts[key],url,path ? path+"."+key : key,owner);
        for (const child of node.children) bind(child,url+"/"+child.name,"",child.type);
    }
    global.NodeObject=Node;
    function load(path) { const result=api.loadScene(String(path)); if(result) generation++; return result; }
    global.__tonatiuhppSceneApi={
        Clear:function(){api.scriptClear(); generation++;},
        getScene:function(){return Node.prototype.getScene();},
        InsertScene:function(node){
            ensure();
            if (!(node instanceof Node) || node.live || node.type!=="TSeparatorKit") fail("InsertScene requires a detached group.");
            api.scriptInsert("//Node",identifier(node.name),node.type,node.body());
            bind(node,"//Node/"+node.name,"",node.type);
        },
        loadScene:load,
        SetRaysNumber:function(n){api.scriptRays(n);},
        SetRaysGrid:function(w,h){api.scriptGrid(w,h);},
        FindInterception:function(surface,rays,show){return api.scriptInterception(String(surface),rays,Boolean(show));},
        ChangeSunPosition:function(){ensure();return api.scriptSun(Array.prototype.slice.call(arguments));},
        SetValue:function(url,key,value){
            const matches=api.listSceneNodes().filter(row=>row.url===String(url));
            if(matches.length!==1) fail("Missing or ambiguous scene URL: "+url);
            if(matches[0].kind==="group") return api.SetValue(String(url),String(key),String(value));
            if(matches[0].kind==="other") return liveNode("TrackerKit",String(url),"","TrackerKit").setParameter(key,value);
            fail("Use NodeObject component access to edit a surface.");
        },
        Run:function(seed){return api.scriptRun(seed);},
        RunFluxAnalysis:function(){return api.scriptFlux(Array.prototype.slice.call(arguments));}
    };
    for (const name of ["SetExportAllPhotonMap","SetExportCoordinates","SetExportIntersectionSurface",
        "SetExportIntersectionSurfaceSide","SetExportPhotonMapType","SetExportPreviousNextPhotonID",
        "SetExportTypeParameterValue","AddExportSurfaceURL","SetPhotonBufferSize","SetPhotonBufferAppend"]) {
        global.__tonatiuhppSceneApi[name]=function(){api.scriptExport(name,Array.prototype.slice.call(arguments));};
    }
})(this);
)JS";
