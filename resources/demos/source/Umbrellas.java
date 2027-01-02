import javafx.animation.AnimationTimer;
import javafx.application.Application;
import javafx.scene.*;
import javafx.scene.paint.Color;
import javafx.scene.shape.*;
import javafx.scene.transform.*;
import javafx.stage.Stage;

/** Umbrellas that turn, as many as -Dumbrellas says: to count frames per second. The same with only gamp is examples/Umbrellas.cpp. */
public class Umbrellas extends Application {
    @Override public void start(Stage stage) {
        int n = Integer.getInteger("umbrellas", 1), across = (int) Math.ceil(Math.sqrt(1.6 * n)), down = (n + across - 1) / across;
        double size = Math.min(640.0 / across, 400.0 / down);
        Group all = new Group();
        Rotate[] turns = new Rotate[n];
        for (int i = 0; i < n; i++) {
            Path gamp = new Path(new MoveTo(-100, 0),
                new QuadCurveTo(-100, -100, 0, -100), new QuadCurveTo(100, -100, 100, 0),
                new QuadCurveTo(67, -24, 34, 0), new QuadCurveTo(0, -24, -34, 0), new QuadCurveTo(-67, -24, -100, 0));
            gamp.setFill(Color.web("#2b45d6"));
            gamp.setStroke(null);
            turns[i] = new Rotate(0);
            gamp.getTransforms().addAll(new Translate(640.0 * (i % across + 0.5) / across, 400.0 * (i / across + 0.5) / down), new Scale(size / 220, size / 220), turns[i]);
            all.getChildren().add(gamp);
        }
        stage.setTitle("Umbrellas");
        stage.setScene(new Scene(all, 640, 400, Color.WHITE));
        stage.show();
        new AnimationTimer() {
            long begin;
            @Override public void handle(long now) {
                if (begin == 0) begin = now;
                for (int i = 0; i < n; i++) turns[i].setAngle((now - begin) / 1e7 + 7 * i);
            }
        }.start();
    }

    public static void main(String[] args) { launch(args); }
}
