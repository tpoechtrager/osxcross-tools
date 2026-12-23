# Writes generated projects and runs Apple's xcodebuild on them.

import hashlib
import json
import os
import shutil
import subprocess


def ident(*parts):
    return hashlib.md5("/".join(parts).encode()).hexdigest()[:24].upper()


def quote(text):
    out = '"'
    for c in text:
        out += {"\\": "\\\\", '"': '\\"', "\n": "\\n", "\t": "\\t"}.get(c, c)
    return out + '"'


def openstep(value, indent=0):
    tabs = "\t" * indent
    if isinstance(value, dict):
        return "{\n" + "".join(
            "%s\t%s = %s;\n" % (tabs, quote(k), openstep(v, indent + 1))
            for k, v in value.items()) + tabs + "}"
    if isinstance(value, list):
        return "(\n" + "".join("%s\t%s,\n" % (tabs, openstep(v, indent + 1))
                               for v in value) + tabs + ")"
    return quote(str(value))


class Project:
    """Collects the objects of a project.pbxproj."""

    def __init__(self, name):
        self.name = name
        self.objects = {}
        self.children = []
        self.products = []
        self.targets = []

    def add(self, isa, key, **fields):
        identifier = ident(self.name, isa, key)
        self.objects[identifier] = dict(isa=isa, **fields)
        return identifier

    def file(self, path, kind, tree="<group>"):
        identifier = ident(self.name, "PBXFileReference", path)
        if identifier not in self.objects:
            self.add("PBXFileReference", path, lastKnownFileType=kind,
                     path=path, sourceTree=tree)
            self.children.append(identifier)
        return identifier

    def configurations(self, key, configs):
        """configs: {name: (settings, reference of the .xcconfig)}"""
        ids = []
        for name, (settings, base) in configs.items():
            fields = {"buildSettings": settings, "name": name}
            if base:
                fields["baseConfigurationReference"] = base
            ids.append(self.add("XCBuildConfiguration", key + ":" + name,
                                **fields))
        return self.add("XCConfigurationList", key, buildConfigurations=ids,
                        defaultConfigurationIsVisible="0",
                        defaultConfigurationName=list(configs)[-1])

    def phase(self, isa, key, files=(), **fields):
        """files: references, or (reference, settings of the build file)"""
        ids = []
        for number, entry in enumerate(files):
            reference, settings = entry if isinstance(entry, tuple) \
                else (entry, None)
            extra = {"settings": settings} if settings else {}
            ids.append(self.add("PBXBuildFile", "%s:%s:%d" %
                                (key, reference, number),
                                fileRef=reference, **extra))
        return self.add(isa, key, buildActionMask="2147483647", files=ids,
                        runOnlyForDeploymentPostprocessing="0", **fields)

    def target(self, name, product_type, product, kind, phases, configs,
               dependencies=()):
        reference = self.add("PBXFileReference", "product:" + name,
                             explicitFileType=kind, includeInIndex="0",
                             path=product, sourceTree="BUILT_PRODUCTS_DIR")
        self.products.append(reference)
        proxies = []
        for other in dependencies:
            proxy = self.add("PBXContainerItemProxy", name + ">" + other,
                             containerPortal=ident(self.name, "PBXProject",
                                                   "project"),
                             proxyType="1",
                             remoteGlobalIDString=ident(
                                 self.name, "PBXNativeTarget", other),
                             remoteInfo=other)
            proxies.append(self.add(
                "PBXTargetDependency", name + ">" + other,
                target=ident(self.name, "PBXNativeTarget", other),
                targetProxy=proxy))
        self.targets.append(self.add(
            "PBXNativeTarget", name, buildPhases=phases, buildRules=[],
            buildConfigurationList=self.configurations("target " + name,
                                                       configs),
            dependencies=proxies, name=name, productName=name,
            productReference=reference, productType=product_type))
        return reference

    def write(self, directory, configs):
        products = self.add("PBXGroup", "products", children=self.products,
                            name="Products", sourceTree="<group>")
        main = self.add("PBXGroup", "main",
                        children=self.children + [products],
                        sourceTree="<group>")
        root = self.add(
            "PBXProject", "project",
            attributes={"LastUpgradeCheck": "2600"},
            buildConfigurationList=self.configurations("project", configs),
            compatibilityVersion="Xcode 14.0", developmentRegion="en",
            hasScannedForEncodings="0", knownRegions=["en", "de", "Base"],
            mainGroup=main, productRefGroup=products, projectDirPath="",
            projectRoot="", targets=self.targets)
        path = os.path.join(directory, self.name + ".xcodeproj")
        os.makedirs(path, exist_ok=True)
        write(os.path.join(path, "project.pbxproj"),
              "// !$*UTF8*$!\n" + openstep({
                  "archiveVersion": "1", "classes": {}, "objectVersion": "56",
                  "objects": self.objects, "rootObject": root}) + "\n")


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(text.encode("utf-8", "surrogateescape"))


def read(path):
    with open(path, encoding="utf-8", errors="surrogateescape") as f:
        return f.read()


RUNNER = r'''
import concurrent.futures, json, os, shutil, subprocess, sys, time
root = os.path.abspath(sys.argv[1])
env = dict(os.environ, LC_ALL="en_US.UTF-8")
if sys.argv[2]:
    env["DEVELOPER_DIR"] = os.path.expanduser(sys.argv[2])
def one(name):
    path = os.path.join(root, name)
    args = json.load(open(path + "/args.json"))
    end = time.time() + 3000
    with open(path + "/apple.out", "wb") as out, \
            open(path + "/apple.err", "wb") as err:
        p = subprocess.Popen(["nice", "xcodebuild"] + args, cwd=path, env=env,
                             stdout=out, stderr=err)
        while p.poll() is None:
            time.sleep(.2)
            full = shutil.disk_usage(path).free < 10 * 1000 ** 3
            if full or time.time() > end:
                p.kill()
                err.write(b"disk full" if full else b"timeout")
    open(path + "/apple.rc", "w").write(str(p.returncode))
    if os.path.exists(root + "/../collect.py"):
        tree = subprocess.run([sys.executable, root + "/../collect.py", path],
                              stdout=subprocess.PIPE).stdout
        open(path + "/apple.tree", "wb").write(tree)
    shutil.rmtree(path + "/build", ignore_errors=True)
with concurrent.futures.ThreadPoolExecutor(4) as pool:
    list(pool.map(one, sorted(os.listdir(root))))
'''


def run_apple(options, root, collect=""):
    """Runs Apple's xcodebuild in each directory of root.

    collect is a script that writes a description of the products.
    """
    remote = "%s/%s" % (options.remote, os.path.basename(root))
    run = lambda command, **kw: subprocess.run(
        ["ssh", options.host, command], check=True, **kw)
    copy = lambda *args: subprocess.run(["rsync", "-a"] + list(args),
                                        check=True)
    run("mkdir -p '%s' && cd '%s' && rm -f collect.py" % (remote,
                                                         options.remote))
    copy("--delete", root + "/", "%s:%s/" % (options.host, remote))
    if collect:
        run("cat > '%s/collect.py'" % options.remote, input=collect.encode())
    run("cat > '%s/run.py' && python3 '%s/run.py' '%s' '%s'" % (
        options.remote, options.remote, remote, options.developer_dir),
        input=RUNNER.encode())
    copy("--include=*/", "--include=apple.*", "--exclude=*",
         "%s:%s/" % (options.host, remote), root + "/")
    run("rm -rf '%s'" % remote)


def run_ours(options, directory, args, env=None):
    result = subprocess.run([options.xcodebuild] + args, cwd=directory,
                            env=env, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE)
    return (result.stdout.decode("utf-8", "surrogateescape"),
            result.stderr.decode("utf-8", "surrogateescape"),
            result.returncode)


def new_directory(directory):
    shutil.rmtree(directory, ignore_errors=True)
    os.makedirs(directory)
