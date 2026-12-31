package com.s3g.fizr;
import java.io.*;
import java.nio.file.*;
/** Export the arrays the Android app would send over JNI, including its legacy migrations. */
public final class ProjectOracle {
    private static void require(boolean ok,String description) {
        if(!ok) throw new AssertionError(description);
    }
    public static void main(String[] args) throws Exception {
        if (args.length>2 && args[2].equals("--fixture")) {
            FizrScore score=new FizrScore();
            score.ensureSlot(9);
            FizrFactory scene=new FizrFactory(5);
            score.scenes[9]=scene.patch;
            score.names[9]="Échange";
            for(int i=0;i<4;++i) score.clips[9][i]=new FizrFactory(i).clip;
            score.selectedClipIndex[9]=2;
            FizrFactory.add(score,6,-1);
            score.assign(0,9); score.assign(1,0);
            FizrState working=scene.patch.copy();
            working.set(FizrState.OUT,46);
            try(OutputStream out=Files.newOutputStream(Paths.get(args[0]))) {
                new FizrProject(working,score,9,60,-25,8,true,true,false,true).write(out);
            }
        }
        FizrProject p;
        try(InputStream in=Files.newInputStream(Paths.get(args[0]))) { p=FizrProject.read(in); }
        if (args.length>2 && args[2].equals("--roundtrip")) {
            FizrScore s=p.score;
            require(p.scene==9 && s.scenes.length==16 && s.scenes[1]==null,"sparse directory");
            require(s.title(9).equals("Échange / 東京") && s.selectedClipIndex[9]==2,"scene / variant");
            require(s.length==2 && s.sceneAt[0]==0 && s.sceneAt[1]==9 && s.rate==720
                    && s.fadeAt[0]==122 && s.fadeAt[1]==421 && s.liveFade==700,"arrangement");
            require(p.brushGain==-43 && p.brushMod==77 && p.route==21 && p.wires && p.trim && p.mod && p.padEditsRoute,"workspace");
            require(p.patch.value[FizrState.REGEN]==43 && s.scenes[9].value[FizrState.DEPTH]==73,"working / stored patch");
            require(s.scenes[9].value[FizrState.baySlot(3,2)]==10 && s.scenes[9].value[FizrState.bayWire(3,2)]==2,"patchbay");
            FizrClip c=s.clips[9][2];
            require(c.length==1321 && c.enabled && c.lanes.get(FizrState.DEPTH).get(0)==73 &&
                    c.lanes.get(FizrClip.STRIKE_EVENT).get(0)==32,"authored clip");
            for (int i:new int[]{0,1,3}) require(s.clips[9][i].encode().equals(new FizrFactory(i).clip.encode()),"unchanged variant");
            s.names[9]="Retour / 東京";
            s.selectedClipIndex[9]=1;
            p.patch.set(FizrState.REGEN,71);
            try(OutputStream out=Files.newOutputStream(Paths.get(args[1]))) {p.write(out);}
            return;
        }
        try(DataOutputStream out=new DataOutputStream(Files.newOutputStream(Paths.get(args[1])))) {
            float[] patch=new float[FizrState.COUNT]; p.patch.pack(patch);
            for(float v:patch) out.writeFloat(v);
            out.writeInt(p.scene);
            int variant=p.scene<0?0:p.score.selectedClipIndex[p.scene];
            out.writeInt(variant);
            float[] packet=new float[FizrClip.PACKED_SIZE];
            if(p.scene>=0) p.score.clips[p.scene][variant].pack(packet); else packet[0]=4000;
            for(float v:packet) out.writeFloat(v);
            float[] sequence=new float[FizrScore.PACKED_SIZE]; p.score.pack(sequence);
            for(float v:sequence) out.writeFloat(v);
        }
    }
}
