package com.s3g.fizr;

import java.io.*;
import java.nio.file.*;
import java.util.function.IntUnaryOperator;

// Build-time bridge to the Android serializer. The plug-in has no Java runtime dependency.
public final class DesktopSchema {
    static void array(PrintWriter out, String name, int length, IntUnaryOperator item, String type) {
        out.println("inline constexpr " + type + " " + name + "[] = {");
        for (int i = 0; i < length; ++i) {
            if (i % 40 == 0) out.println();
            out.print(item.applyAsInt(i) + ",");
        }
        out.println("};");
    }
    public static void main(String[] args) throws IOException {
        Path dir = Paths.get(args[0]);
        FizrScore score = new FizrScore();
        int slot = FizrFactory.add(score, 6, -1);
        FizrProject project = new FizrProject(score.scenes[slot], score, slot, 65, 50, 0, true, false, false, false);
        ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        project.write(bytes);
        byte[] starter = bytes.toByteArray();
        Files.write(dir.resolve("Hollow Exchange.fizr"), starter);
        FizrState defaults = new FizrState();
        try (PrintWriter out = new PrintWriter(Files.newBufferedWriter(dir.resolve("thor_schema.h")))) {
            out.println("#pragma once\nnamespace thor {");
            array(out, "minimum", FizrState.COUNT, FizrState::minimum, "int");
            array(out, "maximum", FizrState.COUNT, FizrState::maximum, "int");
            array(out, "defaults", FizrState.COUNT, i -> defaults.value[i], "int");
            array(out, "starter", starter.length, i -> starter[i] & 255, "unsigned char");
            FizrScore library = new FizrScore();
            for (int i=0;i<FizrFactory.NAMES.length;i++) FizrFactory.add(library,i,-1);
            bytes.reset();
            new FizrProject(defaults,library,0,36,62,0,true,false,false,false).write(bytes);
            byte[] factory = bytes.toByteArray();
            out.println("inline constexpr const char* factoryRouting[] = {");
            for (String route : FizrFactory.ROUTING)
                out.println("\"" + route.replace("\\", "\\\\").replace("\"", "\\\"") + "\",");
            out.println("};");
            array(out,"library",factory.length,i -> factory[i]&255,"unsigned char");
            // Derive desktop copy/variation rules directly from the Thor sound definitions.
            out.println("struct SoundField { int first, stride; bool linked, independent; };");
            out.println("inline constexpr SoundField soundFields[][20] = {");
            for (int k=0;k<FizrState.ENGINE_FIELDS.length;k++) {
                int kind=k;
                int[] ids=FizrNodeSound.controls(0,k), adjacent=FizrNodeSound.controls(1,k);
                FizrNodeSound linked=new FizrNodeSound(0,id -> id==FizrState.node(0,FizrState.KIND)?kind:0);
                FizrNodeSound independent=new FizrNodeSound(0,id -> id==FizrState.node(0,FizrState.KIND)?kind:1);
                out.print("{");
                for(int j=0;j<ids.length;j++) out.print("{"+ids[j]+","+(adjacent[j]-ids[j])+","+linked.canVary(0,ids[j])+","+independent.canVary(0,ids[j])+"},");
                out.println("{-1,0,false,false}},");
            }
            out.println("};\n}");
        }
    }
}
