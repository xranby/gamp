import javafx.application.Application;
import javafx.scene.*;
import javafx.scene.paint.Color;
import javafx.scene.shape.*;
import javafx.scene.text.*;
import javafx.stage.Stage;

/** An umbrella that counts how often it was pressed. The same with only gamp is examples/Umbrella.cpp. */
public class Umbrella extends Application {
    int count;

    @Override public void start(Stage stage) {
        Path gamp = new Path(new MoveTo(-100, 0),
            new QuadCurveTo(-100, -100, 0, -100), new QuadCurveTo(100, -100, 100, 0),
            new QuadCurveTo(67, -24, 34, 0), new QuadCurveTo(0, -24, -34, 0), new QuadCurveTo(-67, -24, -100, 0));
        gamp.setFill(Color.web("#2b45d6"));
        gamp.setStroke(null);
        gamp.relocate(220, 130);

        Text text = new Text(0, 310, "Pressed 0 times");
        text.setFont(Font.font("Lato", 32));
        text.setWrappingWidth(640);
        text.setTextAlignment(TextAlignment.CENTER);

        Scene scene = new Scene(new Group(gamp, text), 640, 400, Color.WHITE);
        scene.setOnMousePressed(e -> {
            text.setText("Pressed " + ++count + " times");
            gamp.setScaleX(1 + 0.1 * (count % 5));
            gamp.setScaleY(1 + 0.1 * (count % 5));
        });
        stage.setTitle("Umbrella");
        stage.setScene(scene);
        stage.show();
    }

    public static void main(String[] args) { launch(args); }
}
